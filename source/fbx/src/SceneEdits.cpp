#include <fbxtool/fbx/SceneEdits.h>

#include <ufbx.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

namespace FbxTool::Fbx
{
namespace
{
constexpr std::uint32_t kFirstEditableVersion = 7000;

constexpr std::int64_t kSceneRootId = 0;
constexpr std::int32_t kModelVersion = 232;

// A property's values follow its name, type, label and flags.
constexpr std::size_t kPropertyValue = 4;

constexpr std::size_t kAxisCount = 3;
constexpr std::array<std::string_view, kAxisCount> kAxisProperties{"d|X", "d|Y", "d|Z"};

// The columns of a 4x4 matrix, as FBX stores one.
constexpr std::size_t kMatrixStride = 4;

// A key's attributes are four numbers. The first two are slopes, unless the flag says that they are
// a TCB key's tension and continuity.
constexpr std::size_t kKeyAttributeStride = 4;
constexpr std::size_t kSlopeCount = 2;
constexpr std::int64_t kTcbKeyFlag = 0x200;

// The length a foot's weight joint is given, for it to read as a direction.
constexpr double kFootWeightLength = 100.0;

using Vector = std::array<double, kAxisCount>;

struct SignedAxis
{
	std::size_t index{0};
	double sign{1.0};
};

struct SceneAxes
{
	SignedAxis right{0, 1.0};
	SignedAxis up{1, 1.0};
	SignedAxis front{2, 1.0};
};

// A rotation by quarter turns: each component of the result is one of the operand's, or its negative.
using AxisRotation = std::array<SignedAxis, kAxisCount>;

template <typename T> T &Require(T *found, std::string_view what)
{
	if (!found)
		throw std::runtime_error{std::format("the FBX file has no {}", what)};
	return *found;
}

std::int64_t IdOf(const Record &object)
{
	return ToInteger(object.values.at(0));
}

std::string_view ClassOf(const Record &object)
{
	return object.values.size() > 2 ? std::string_view{object.values[2].data} : std::string_view{};
}

bool IsBone(const Record &object)
{
	const std::string_view className = ClassOf(object);
	return object.name == "Model" && (className == "LimbNode" || className == "Limb" ||
	                                  className == "Root" || className == "Effector");
}

std::vector<Record> &Objects(Document &document)
{
	return Require(document.Find("Objects"), "objects").children;
}

std::vector<Record> &Connections(Document &document)
{
	return Require(document.Find("Connections"), "connections").children;
}

Record *FindObject(Document &document, std::string_view type, std::int64_t id)
{
	auto &objects = Objects(document);
	const auto found = std::ranges::find_if(
	    objects, [&](const Record &object) { return object.name == type && IdOf(object) == id; });
	return found == objects.end() ? nullptr : &*found;
}

Record *FindModel(Document &document, std::string_view name)
{
	auto &objects = Objects(document);
	const auto found = std::ranges::find_if(
	    objects, [&](const Record &object)
	    { return object.name == "Model" && document.ObjectName(object) == name; });
	return found == objects.end() ? nullptr : &*found;
}

struct Connection
{
	std::string_view type;
	std::int64_t child{0};
	std::int64_t parent{0};
	std::string_view property;
};

// Connections of other kinds, from a property, are no concern of these edits.
std::optional<Connection> ReadConnection(const Record &record)
{
	if (record.values.size() < 3 || (record.values[0].data != "OO" && record.values[0].data != "OP"))
		return std::nullopt;
	return Connection{
	    record.values[0].data, ToInteger(record.values[1]), ToInteger(record.values[2]),
	    record.values.size() > 3 ? std::string_view{record.values[3].data} : std::string_view{}};
}

Record *FindProperty(Record &object, std::string_view name)
{
	Record *properties = object.Find("Properties70");
	if (!properties)
		return nullptr;
	const auto found = std::ranges::find_if(
	    properties->children, [&](const Record &property)
	    { return property.values.size() > kPropertyValue && property.values[0].data == name; });
	return found == properties->children.end() ? nullptr : &*found;
}

std::int64_t IntegerProperty(Record &object, std::string_view name, std::int64_t fallback)
{
	const Record *property = FindProperty(object, name);
	return property ? ToInteger(property->values[kPropertyValue]) : fallback;
}

Vector VectorProperty(Record &object, std::string_view name)
{
	Vector vector{};
	if (const Record *property = FindProperty(object, name))
	{
		for (std::size_t axis = 0; axis < kAxisCount; ++axis)
			vector[axis] = ToReal(property->values.at(kPropertyValue + axis));
	}
	return vector;
}

struct PropertyKind
{
	std::string_view type;
	std::string_view label;
	std::string_view flags;
};

constexpr PropertyKind kVectorKind{"Vector3D", "Vector", ""};
constexpr PropertyKind kTranslationKind{"Lcl Translation", "", "A"};

void SetProperty(
    const Document &document, Record &object, std::string_view name, PropertyKind kind,
    std::vector<Value> values)
{
	Record *property = FindProperty(object, name);
	if (!property)
	{
		Record *properties = object.Find("Properties70");
		if (!properties)
		{
			properties = &object.children.emplace_back(Record{"Properties70", {}, {}, true});
			object.hasChildList = true;
		}
		property = &properties->children.emplace_back(
		    Record{
		        "P",
		        {document.MakeString(name), document.MakeString(kind.type),
		         document.MakeString(kind.label), document.MakeString(kind.flags)},
		        {},
		        false});
	}
	property->values.resize(kPropertyValue);
	std::ranges::move(values, std::back_inserter(property->values));
}

void SetVector(
    const Document &document, Record &object, std::string_view name, PropertyKind kind,
    const Vector &vector)
{
	SetProperty(
	    document, object, name, kind,
	    {document.MakeReal(vector[0]), document.MakeReal(vector[1]), document.MakeReal(vector[2])});
}

void SetInteger(
    const Document &document, Record &object, std::string_view name, PropertyKind kind,
    std::int64_t value)
{
	SetProperty(document, object, name, kind, {document.MakeInt(static_cast<std::int32_t>(value))});
}

// The definitions count the objects of each type, and all of them.
void CountDefinition(Document &document, std::string_view type)
{
	Record *definitions = document.Find("Definitions");
	if (!definitions)
		return;
	const auto increment = [](Record &counted)
	{
		if (Record *count = counted.Find("Count"); count && !count->values.empty())
			SetNumber(count->values[0], static_cast<double>(ToInteger(count->values[0]) + 1));
	};
	increment(*definitions);
	for (Record &definition : definitions->children)
	{
		if (definition.name == "ObjectType" && !definition.values.empty() &&
		    definition.values[0].data == type)
		{
			increment(definition);
			return;
		}
	}
	definitions->children.push_back(
	    {"ObjectType",
	     {document.MakeString(type)},
	     {{"Count", {document.MakeInt(1)}, {}, false}},
	     true});
}

std::int64_t AddObject(
    Document &document, std::string_view type, std::string_view name, std::string_view className,
    std::vector<Record> children)
{
	std::int64_t id = kSceneRootId;
	for (const Record &object : Objects(document))
	{
		if (!object.values.empty())
			id = std::max(id, IdOf(object));
	}
	++id;
	Objects(document).push_back(
	    {std::string{type},
	     {document.MakeId(id), document.MakeObjectName(name, type), document.MakeString(className)},
	     std::move(children),
	     true});
	CountDefinition(document, type);
	return id;
}

void Connect(Document &document, std::int64_t child, std::int64_t parent)
{
	Connections(document).push_back(
	    {"C", {document.MakeString("OO"), document.MakeId(child), document.MakeId(parent)}, {}, false});
}

std::int64_t AddModel(
    Document &document, std::string_view name, std::string_view className, std::int64_t parent,
    const Vector &translation = {})
{
	Record version{"Version", {document.MakeInt(kModelVersion)}, {}, false};
	const std::int64_t id = AddObject(document, "Model", name, className, {std::move(version)});
	SetVector(document, Objects(document).back(), "Lcl Translation", kTranslationKind, translation);
	Connect(document, id, parent);
	return id;
}

std::int64_t AddBone(
    Document &document, std::string_view name, std::string_view className, std::int64_t parent,
    const Vector &translation = {})
{
	const std::int64_t bone = AddModel(document, name, className, parent, translation);
	Record flags{"TypeFlags", {document.MakeString("Skeleton")}, {}, false};
	Connect(document, AddObject(document, "NodeAttribute", name, className, {std::move(flags)}), bone);
	return bone;
}

// Only from the top of the scene: a model moved from under another would lose that one's transform.
void MoveModel(Document &document, std::string_view name, std::int64_t parent)
{
	const Record *model = FindModel(document, name);
	if (!model)
		return;
	const std::int64_t id = IdOf(*model);
	for (Record &record : Connections(document))
	{
		const auto connection = ReadConnection(record);
		if (connection && connection->type == "OO" && connection->child == id &&
		    connection->parent != kSceneRootId && FindObject(document, "Model", connection->parent))
			throw std::runtime_error{
			    std::format("'{}' is not at the top of the scene, where Mixamo has it", name)};
		if (connection && connection->type == "OO" && connection->child == id &&
		    connection->parent == kSceneRootId)
		{
			record.values[2] = document.MakeId(parent);
			return;
		}
	}
	Connect(document, id, parent);
}

SceneAxes ReadAxes(Document &document)
{
	SceneAxes axes;
	Record *settings = document.Find("GlobalSettings");
	if (!settings)
		return axes;
	const auto read = [&](SignedAxis &axis, std::string_view name)
	{
		const std::int64_t index =
		    IntegerProperty(*settings, name, static_cast<std::int64_t>(axis.index));
		if (index < 0 || index >= static_cast<std::int64_t>(kAxisCount))
			throw std::runtime_error{std::format("the FBX file's {} is {}", name, index)};
		axis.index = static_cast<std::size_t>(index);
		axis.sign = IntegerProperty(*settings, std::format("{}Sign", name), 1) < 0 ? -1.0 : 1.0;
	};
	read(axes.right, "CoordAxis");
	read(axes.up, "UpAxis");
	read(axes.front, "FrontAxis");
	if (axes.right.index == axes.up.index || axes.up.index == axes.front.index ||
	    axes.front.index == axes.right.index)
		throw std::runtime_error{"the FBX file's axes are not three different ones"};
	return axes;
}

Vector Rotate(const AxisRotation &rotation, const Vector &vector)
{
	Vector rotated{};
	for (std::size_t axis = 0; axis < kAxisCount; ++axis)
		rotated[axis] = rotation[axis].sign * vector[rotation[axis].index];
	return rotated;
}

ufbx_quat ToQuaternion(const AxisRotation &rotation)
{
	ufbx_matrix matrix{};
	for (std::size_t axis = 0; axis < kAxisCount; ++axis)
	{
		Vector unit{};
		unit[axis] = 1.0;
		const Vector column = Rotate(rotation, unit);
		matrix.cols[axis] = {{{column[0], column[1], column[2]}}};
	}
	return ufbx_matrix_to_transform(&matrix).rotation;
}

void RotateMatrix(const AxisRotation &rotation, Record &record)
{
	std::vector<double> matrix = ReadArray(record);
	for (std::size_t column = 0; column + kMatrixStride <= matrix.size(); column += kMatrixStride)
		std::ranges::copy(
		    Rotate(rotation, {{matrix[column], matrix[column + 1], matrix[column + 2]}}),
		    matrix.begin() + static_cast<std::ptrdiff_t>(column));
	WriteArray(record, matrix);
}

void NegateCurve(Record &curve)
{
	if (Record *fallback = curve.Find("Default"); fallback && !fallback->values.empty())
		SetNumber(fallback->values[0], -ToReal(fallback->values[0]));

	if (Record *record = curve.Find("KeyValueFloat"))
	{
		std::vector<double> keys = ReadArray(*record);
		for (double &key : keys)
			key = -key;
		WriteArray(*record, keys);
	}

	Record *record = curve.Find("KeyAttrDataFloat");
	const Record *flagRecord = curve.Find("KeyAttrFlags");
	if (!record || !flagRecord)
		return;
	const std::vector<double> flags = ReadArray(*flagRecord);
	std::vector<double> attributes = ReadArray(*record);
	for (std::size_t key = 0;
	     key < flags.size() && (key + 1) * kKeyAttributeStride <= attributes.size(); ++key)
	{
		if ((static_cast<std::int64_t>(flags[key]) & kTcbKeyFlag) != 0)
			continue;
		for (std::size_t slope = 0; slope < kSlopeCount; ++slope)
			attributes[key * kKeyAttributeStride + slope] *= -1.0;
	}
	WriteArray(*record, attributes);
}

// Turns the curves of the models' translations: each curve moves to the axis its own is turned to.
void RotateTranslationCurves(
    Document &document, const AxisRotation &rotation, const std::set<std::int64_t> &models)
{
	std::set<std::int64_t> curveNodes;
	std::map<std::int64_t, int> uses;
	for (const Record &record : Connections(document))
	{
		const auto connection = ReadConnection(record);
		if (!connection || connection->type != "OP")
			continue;
		++uses[connection->child];
		if (connection->property == "Lcl Translation" && models.contains(connection->parent))
			curveNodes.insert(connection->child);
	}
	const auto requireUnshared = [&](std::int64_t id)
	{
		if (uses[id] > 1)
			throw std::runtime_error{
			    "a top-level object shares its movement with another, which cannot be turned"};
	};

	for (const std::int64_t id : curveNodes)
	{
		requireUnshared(id);
		Record &curveNode = Require(FindObject(document, "AnimationCurveNode", id), "curve node");
		Vector fallback{};
		for (std::size_t axis = 0; axis < kAxisCount; ++axis)
		{
			if (const Record *property = FindProperty(curveNode, kAxisProperties[axis]))
				fallback[axis] = ToReal(property->values[kPropertyValue]);
		}
		fallback = Rotate(rotation, fallback);
		for (std::size_t axis = 0; axis < kAxisCount; ++axis)
		{
			if (Record *property = FindProperty(curveNode, kAxisProperties[axis]))
				SetNumber(property->values[kPropertyValue], fallback[axis]);
		}
	}

	std::vector<std::int64_t> negated;
	for (Record &record : Connections(document))
	{
		const auto connection = ReadConnection(record);
		if (!connection || connection->type != "OP" || !curveNodes.contains(connection->parent))
			continue;
		const auto source = std::ranges::find(kAxisProperties, connection->property);
		if (source == kAxisProperties.end())
			continue;
		const auto sourceAxis = static_cast<std::size_t>(source - kAxisProperties.begin());
		const auto target = std::ranges::find(rotation, sourceAxis, &SignedAxis::index);
		if (target->sign < 0.0)
		{
			requireUnshared(connection->child);
			negated.push_back(connection->child);
		}
		record.values[3] =
		    document.MakeString(kAxisProperties[static_cast<std::size_t>(target - rotation.begin())]);
	}
	for (const std::int64_t id : negated)
		NegateCurve(Require(FindObject(document, "AnimationCurve", id), "animation curve"));
}

// A model that does not say whether its rotation is active takes the file's template for models, and
// ufbx takes it as active when there is none.
std::int64_t DefaultRotationActive(Document &document)
{
	Record *definitions = document.Find("Definitions");
	if (!definitions)
		return 1;
	for (Record &definition : definitions->children)
	{
		if (definition.values.empty() || definition.values[0].data != "Model")
			continue;
		if (Record *properties = definition.Find("PropertyTemplate"))
			return IntegerProperty(*properties, "RotationActive", 1);
	}
	return 1;
}

// The transform of a top-level model is turned by its pre-rotation, so its rotation keys stay as they
// are. Its pivot stays too, and its offset takes up the difference.
void RotateModel(Document &document, const AxisRotation &rotation, Record &model)
{
	SetVector(
	    document, model, "Lcl Translation", kTranslationKind,
	    Rotate(rotation, VectorProperty(model, "Lcl Translation")));

	const Vector pivot = VectorProperty(model, "RotationPivot");
	const Vector offset = VectorProperty(model, "RotationOffset");
	if (pivot != Vector{} || offset != Vector{})
	{
		Vector turned =
		    Rotate(rotation, {offset[0] + pivot[0], offset[1] + pivot[1], offset[2] + pivot[2]});
		for (std::size_t axis = 0; axis < kAxisCount; ++axis)
			turned[axis] -= pivot[axis];
		SetVector(document, model, "RotationOffset", kVectorKind, turned);
	}

	// Without RotationActive a model's pre-rotation, post-rotation and rotation order have no effect,
	// and turning it on must not give them one.
	Vector preRotation{};
	if (IntegerProperty(model, "RotationActive", DefaultRotationActive(document)) != 0 &&
	    IntegerProperty(model, "RotationSpaceForLimitOnly", 0) == 0)
		preRotation = VectorProperty(model, "PreRotation");
	else
	{
		SetVector(document, model, "PostRotation", kVectorKind, {});
		SetInteger(document, model, "RotationOrder", {"enum", "", ""}, 0);
	}
	const ufbx_quat turned = ufbx_quat_mul(
	    ToQuaternion(rotation),
	    ufbx_euler_to_quat(
	        {{{preRotation[0], preRotation[1], preRotation[2]}}}, UFBX_ROTATION_ORDER_XYZ));
	const ufbx_vec3 euler = ufbx_quat_to_euler(turned, UFBX_ROTATION_ORDER_XYZ);
	SetVector(document, model, "PreRotation", kVectorKind, {euler.x, euler.y, euler.z});
	SetInteger(document, model, "RotationActive", {"bool", "", ""}, 1);
	SetInteger(document, model, "RotationSpaceForLimitOnly", {"bool", "", ""}, 0);
}
} // namespace

void SceneDeleter::operator()(ufbx_scene *scene) const
{
	ufbx_free_scene(scene);
}

ScenePointer LoadScene(std::string_view bytes)
{
	ufbx_error error{};
	ScenePointer scene{ufbx_load_memory(bytes.data(), bytes.size(), nullptr, &error)};
	if (!scene)
		throw std::runtime_error{std::format(
		    "not a readable FBX file: {}",
		    std::string_view{error.description.data, error.description.length})};
	return scene;
}

void RequireEditable(const Document &document)
{
	if (document.Version() < kFirstEditableVersion)
		throw std::runtime_error{std::format(
		    "FBX version {} is too old to edit; export the file as FBX 2011 or later",
		    document.Version())};
}

std::vector<RenamedBone> RenameBones(Document &document, const BoneMap &boneMap)
{
	std::vector<RenamedBone> renamed;
	for (Record &object : Objects(document))
	{
		if (!IsBone(object))
			continue;
		const auto entry = boneMap.find(document.ObjectName(object));
		if (entry == boneMap.end())
			continue;
		document.SetObjectName(object, entry->second);
		renamed.push_back({entry->first, entry->second});
		if (entry->second == "Hips")
		{
			const Vector translation = VectorProperty(object, "Lcl Translation");
			SetVector(
			    document, object, "Lcl Translation", kTranslationKind, {0.0, translation[1], 0.0});
		}
	}
	return renamed;
}

void ApplyMixamoFixes(Document &document)
{
	constexpr std::array<std::array<std::string_view, 2>, 3> kMeshNames{
	    {{"default", "Eyes"}, {"Tops", "Top"}, {"Bottoms", "Bottom"}}};
	for (const auto &[oldName, newName] : kMeshNames)
	{
		if (Record *model = FindModel(document, oldName))
			document.SetObjectName(*model, newName);
	}

	const std::int64_t meshes = AddModel(document, "Meshes", "Null", kSceneRootId);
	for (const std::string_view name : {"Body", "Bottom", "Eyes", "Eyelashes", "Hair", "Top", "Shoes"})
		MoveModel(document, name, meshes);

	// MetaHuman's root bone is the top of its skeleton. Unreal would take a proxy above it for the
	// root.
	if (FindModel(document, "pelvis"))
	{
		MoveModel(document, "pelvis", AddBone(document, "root", "Root", kSceneRootId));
		return;
	}
	const std::int64_t proxy = AddModel(document, "RootProxy", "Null", kSceneRootId);
	MoveModel(document, "Hips", AddBone(document, "Root", "Root", proxy));
}

void AddIkJoints(Document &document)
{
	enum class Placement : std::uint8_t
	{
		Offset,
		AboveParent,
		OnGround,
	};
	struct IkJoint
	{
		std::string_view name;
		std::string_view parent;
		Placement placement{Placement::Offset};
		Vector offset{};
	};
	constexpr std::array<IkJoint, 8> kJoints{{
	    {"RightFootIKTarget", "RightFoot", Placement::OnGround},
	    {"RightFootIKWeight", "RightFoot", Placement::AboveParent},
	    {"LeftFootIKTarget", "LeftFoot", Placement::OnGround},
	    {"LeftFootIKWeight", "LeftFoot", Placement::AboveParent},
	    {"RightHandIK", "RightHand", Placement::Offset, {0.0, 20.0, 0.0}},
	    {"LeftHandIK", "LeftHand", Placement::Offset, {0.0, 20.0, 0.0}},
	    {"HeadIKLook", "Head", Placement::Offset, {0.0, 0.0, 6.0}},
	    {"Camera", "Head", Placement::Offset, {0.0, 8.3, 7.4}},
	}};

	const ScenePointer scene = LoadScene(document.Serialise());
	const SignedAxis up = ReadAxes(document).up;
	for (const IkJoint &joint : kJoints)
	{
		const Record *parent = FindModel(document, joint.parent);
		const ufbx_node *node =
		    ufbx_find_node_len(scene.get(), joint.parent.data(), joint.parent.size());
		if (!parent || !node)
			continue;

		Vector offset = joint.offset;
		if (joint.placement != Placement::Offset)
		{
			const ufbx_vec3 position = node->node_to_world.cols[kAxisCount];
			const double height = up.sign * Vector{position.x, position.y, position.z}[up.index];
			Vector world{};
			world[up.index] =
			    up.sign * (joint.placement == Placement::OnGround ? -height : kFootWeightLength);

			const ufbx_quat rotation = ufbx_matrix_to_transform(&node->node_to_world).rotation;
			const ufbx_quat inverse{{{-rotation.x, -rotation.y, -rotation.z, rotation.w}}};
			const ufbx_vec3 local = ufbx_quat_rotate_vec3(inverse, {{{world[0], world[1], world[2]}}});
			offset = {local.x, local.y, local.z};
		}
		AddBone(document, joint.name, "LimbNode", IdOf(*parent), offset);
	}
}

std::string RenameFirstAnimation(Document &document, std::string_view name)
{
	auto &objects = Objects(document);
	const auto stack = std::ranges::find(objects, "AnimationStack", &Record::name);
	if (stack == objects.end())
		return {};
	std::string oldName = document.ObjectName(*stack);
	document.SetObjectName(*stack, name);

	const Value stored = document.MakeString(name);
	const auto renameValue = [&](Record &record, std::size_t index)
	{
		if (record.values.size() > index && record.values[index].data == oldName)
			record.values[index] = stored;
	};
	if (Record *takes = document.Find("Takes"))
	{
		for (Record &take : takes->children)
			renameValue(take, 0);
	}
	if (Record *documents = document.Find("Documents"))
	{
		for (Record &entry : documents->children)
		{
			if (Record *active = FindProperty(entry, "ActiveAnimStackName"))
				renameValue(*active, kPropertyValue);
		}
	}
	return oldName;
}

bool TurnScene(Document &document, UpAxis upAxis)
{
	const SceneAxes axes = ReadAxes(document);
	const bool isZUp = upAxis == UpAxis::Z;
	const AxisRotation rotation =
	    isZUp ? AxisRotation{axes.right, SignedAxis{axes.front.index, -axes.front.sign}, axes.up}
	          : AxisRotation{axes.right, axes.up, axes.front};

	// An odd permutation or an odd number of signs mirrors, and both together do not.
	const bool isOdd = (rotation[1].index + kAxisCount - rotation[0].index) % kAxisCount != 1;
	const bool isNegative = rotation[0].sign * rotation[1].sign * rotation[2].sign < 0.0;
	if (isOdd != isNegative)
		return false;

	bool isTurned = false;
	for (std::size_t axis = 0; axis < kAxisCount; ++axis)
		isTurned |= rotation[axis].index != axis || rotation[axis].sign < 0.0;
	if (!isTurned)
		return true;

	// A model connected to no other is at the top, whether or not the file connects it to the root.
	std::set<std::int64_t> models;
	for (const Record &object : Objects(document))
	{
		if (object.name == "Model")
			models.insert(IdOf(object));
	}
	std::set<std::int64_t> topLevel = models;
	for (const Record &record : Connections(document))
	{
		const auto connection = ReadConnection(record);
		if (connection && connection->type == "OO" && models.contains(connection->parent))
			topLevel.erase(connection->child);
	}
	for (const std::int64_t id : topLevel)
		RotateModel(document, rotation, Require(FindObject(document, "Model", id), "model"));
	RotateTranslationCurves(document, rotation, topLevel);

	// Bind poses and skin clusters hold their bones' transforms in the world.
	for (Record &object : Objects(document))
	{
		for (Record &child : object.children)
		{
			if (object.name == "Deformer" &&
			    (child.name == "TransformLink" || child.name == "TransformAssociateModel"))
				RotateMatrix(rotation, child);
			else if (object.name == "Pose" && child.name == "PoseNode")
			{
				if (Record *matrix = child.Find("Matrix"))
					RotateMatrix(rotation, *matrix);
			}
		}
	}

	constexpr PropertyKind kInteger{"int", "Integer", ""};
	Record &settings = Require(document.Find("GlobalSettings"), "global settings");
	SetInteger(document, settings, "UpAxis", kInteger, isZUp ? 2 : 1);
	SetInteger(document, settings, "UpAxisSign", kInteger, 1);
	SetInteger(document, settings, "FrontAxis", kInteger, isZUp ? 1 : 2);
	SetInteger(document, settings, "FrontAxisSign", kInteger, isZUp ? -1 : 1);
	SetInteger(document, settings, "CoordAxis", kInteger, 0);
	SetInteger(document, settings, "CoordAxisSign", kInteger, 1);
	return true;
}
} // namespace FbxTool::Fbx
