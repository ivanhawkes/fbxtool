#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace FbxTool::Fbx
{
struct Value
{
	// The binary format's type code. An ASCII file has only 'S', a quoted string, and kToken, any
	// other text.
	char type{};

	// The payload as the file holds it, without a string's length. An array keeps its header and its
	// compression, so one that is not edited is written back unchanged.
	std::string data;
};

constexpr char kToken = 'T';

struct Record
{
	std::string name;
	std::vector<Value> values;
	std::vector<Record> children;

	// Whether the file gives the record a child list, which may be empty.
	bool hasChildList{false};

	[[nodiscard]] Record *Find(std::string_view childName);
	[[nodiscard]] const Record *Find(std::string_view childName) const;
};

// An FBX file as its tree of records, with nothing interpreted: what is not edited is written back as
// it was read. A binary file round-trips to the byte, but for the padding of a footer Blender wrote; an
// ASCII file loses its comments and spacing.
class Document
{
  public:
	// Throws std::runtime_error for bytes that are not FBX, or are damaged.
	[[nodiscard]] static Document Parse(std::string_view bytes);
	[[nodiscard]] std::string Serialise() const;

	[[nodiscard]] Record *Find(std::string_view name)
	{
		return m_root.Find(name);
	}
	[[nodiscard]] const Record *Find(std::string_view name) const
	{
		return m_root.Find(name);
	}
	[[nodiscard]] std::uint32_t Version() const
	{
		return m_version;
	}

	[[nodiscard]] Value MakeInt(std::int32_t value) const;
	[[nodiscard]] Value MakeId(std::int64_t value) const;
	[[nodiscard]] Value MakeReal(double value) const;
	[[nodiscard]] Value MakeString(std::string_view value) const;

	// An object's name, which binary files store as "name\0\1class" and ASCII files as "class::name".
	[[nodiscard]] Value MakeObjectName(std::string_view name, std::string_view className) const;
	[[nodiscard]] std::string ObjectName(const Record &object) const;
	void SetObjectName(Record &object, std::string_view name) const;

  private:
	Record m_root;
	std::uint32_t m_version{0};
	bool m_isAscii{false};

	// What follows the records of a binary file, without the padding between the two parts. The first
	// is a checksum of the creation time, which is never edited.
	std::string m_footerId;
	std::string m_footer;
};

[[nodiscard]] double ToReal(const Value &value);
[[nodiscard]] std::int64_t ToInteger(const Value &value);

// Changes a number's value and keeps its type.
void SetNumber(Value &value, double number);

// A numeric array, whichever way the file stores it. Writing keeps the element type and must not
// change the element count.
[[nodiscard]] std::vector<double> ReadArray(const Record &record);
void WriteArray(Record &record, const std::vector<double> &numbers);
} // namespace FbxTool::Fbx
