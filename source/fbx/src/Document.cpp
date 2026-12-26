#include <fbxtool/fbx/Document.h>

#include <ufbx.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <format>
#include <limits>
#include <stdexcept>

namespace FbxTool::Fbx
{
namespace
{
constexpr std::string_view kBinaryMagic{"Kaydara FBX Binary  \0\x1a\0", 23};
constexpr std::string_view kNameSeparator{"\0\1", 2};
constexpr std::string_view kAsciiNameSeparator{"::"};

// From this version a binary record's offsets and counts are 64-bit.
constexpr std::uint32_t kWideOffsetsVersion = 7500;

// Deeper than any file nests, and shallow enough that a hostile one cannot exhaust the stack.
constexpr int kMaxDepth = 64;

constexpr std::size_t kFooterIdSize = 16;
constexpr std::size_t kFooterSize = 144;
constexpr std::size_t kFooterAlignment = 16;

// Deflate cannot expand by more than this, so an array claiming more is damaged.
constexpr std::uint64_t kMaxDeflateRatio = 1032;

constexpr std::uint32_t kRawEncoding = 0;
constexpr std::uint32_t kDeflateEncoding = 1;

template <typename T> T Load(std::string_view bytes, std::size_t offset = 0)
{
	if (offset > bytes.size() || bytes.size() - offset < sizeof(T))
		throw std::runtime_error{"FBX value is truncated"};
	T value{};
	std::memcpy(&value, bytes.data() + offset, sizeof(T));
	return value;
}

template <typename T> void Append(std::string &out, T value)
{
	char bytes[sizeof(T)];
	std::memcpy(bytes, &value, sizeof(T));
	out.append(bytes, sizeof(T));
}

template <typename T> std::string ToBytes(T value)
{
	std::string bytes;
	Append(bytes, value);
	return bytes;
}

// Calls the visitor with a zero of the C++ type an element code names.
template <typename Visitor> auto WithElementType(char type, Visitor visitor)
{
	switch (type)
	{
		case 'C':
		case 'B':
		case 'Z':
		case 'b':
		case 'c': return visitor(std::int8_t{});
		case 'Y': return visitor(std::int16_t{});
		case 'I':
		case 'i': return visitor(std::int32_t{});
		case 'L':
		case 'l': return visitor(std::int64_t{});
		case 'F':
		case 'f': return visitor(float{});
		case 'D':
		case 'd': return visitor(double{});
		default: throw std::runtime_error{std::format("FBX value type {:#x} is not a number", type)};
	}
}

template <typename T> T ParseToken(std::string_view token)
{
	T number{};
	const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), number);
	if (error != std::errc{} || end != token.data() + token.size())
		throw std::runtime_error{std::format("'{}' is not a number", token)};
	return number;
}

class BinaryReader
{
  public:
	BinaryReader(std::string_view bytes, bool isWide) : m_bytes{bytes}, m_isWide{isWide}
	{
	}

	std::string_view Take(std::uint64_t size)
	{
		if (size > m_bytes.size() - m_position)
			throw std::runtime_error{"FBX file is truncated"};
		const std::string_view taken = m_bytes.substr(m_position, size);
		m_position += size;
		return taken;
	}

	// False at the empty record that ends a list.
	bool ReadRecord(Record &record, int depth)
	{
		if (depth > kMaxDepth)
			throw std::runtime_error{"FBX records nest too deeply"};

		const std::uint64_t end = TakeOffset();
		const std::uint64_t valueCount = TakeOffset();
		const std::uint64_t valueSize = TakeOffset();
		record.name = Take(Load<std::uint8_t>(Take(1)));
		if (end == 0)
			return false;
		if (end > m_bytes.size() || end < m_position || valueSize > end - m_position)
			throw std::runtime_error{std::format("FBX record '{}' has a bad size", record.name)};

		const std::uint64_t valuesEnd = m_position + valueSize;
		for (std::uint64_t index = 0; index < valueCount; ++index)
			record.values.push_back(ReadValue());
		if (m_position != valuesEnd)
			throw std::runtime_error{std::format("FBX record '{}' has bad values", record.name)};

		record.hasChildList = m_position < end;
		while (m_position < end)
		{
			Record child;
			if (!ReadRecord(child, depth + 1))
				break;
			record.children.push_back(std::move(child));
		}
		if (m_position != end)
			throw std::runtime_error{std::format("FBX record '{}' has bad children", record.name)};
		return true;
	}

	[[nodiscard]] bool AtEnd() const
	{
		return m_position == m_bytes.size();
	}
	[[nodiscard]] std::string_view Rest() const
	{
		return m_bytes.substr(m_position);
	}

  private:
	std::uint64_t TakeOffset()
	{
		return m_isWide ? Load<std::uint64_t>(Take(sizeof(std::uint64_t)))
		                : Load<std::uint32_t>(Take(sizeof(std::uint32_t)));
	}

	Value ReadValue()
	{
		const char type = Take(1).front();
		switch (type)
		{
			case 'S':
			case 'R':
				return {type, std::string{Take(Load<std::uint32_t>(Take(sizeof(std::uint32_t))))}};
			case 'b':
			case 'c':
			case 'i':
			case 'l':
			case 'f':
			case 'd':
			{
				std::string data{Take(3 * sizeof(std::uint32_t))};
				data += Take(Load<std::uint32_t>(data, 2 * sizeof(std::uint32_t)));
				return {type, std::move(data)};
			}
			default:
				return {
				    type,
				    std::string{Take(WithElementType(type, [](auto zero) { return sizeof(zero); }))}};
		}
	}

	std::string_view m_bytes;
	std::uint64_t m_position{0};
	bool m_isWide;
};

class AsciiReader
{
  public:
	explicit AsciiReader(std::string_view text) : m_text{text}
	{
	}

	std::vector<Record> ReadRecords(int depth)
	{
		if (depth > kMaxDepth)
			throw std::runtime_error{"FBX records nest too deeply"};

		std::vector<Record> records;
		for (SkipSpace(); m_position < m_text.size() && m_text[m_position] != '}'; SkipSpace())
			records.push_back(ReadRecord(depth));
		return records;
	}

	[[nodiscard]] bool AtEnd() const
	{
		return m_position == m_text.size();
	}

  private:
	[[nodiscard]] bool At(char character) const
	{
		return m_position < m_text.size() && m_text[m_position] == character;
	}

	void SkipSpace()
	{
		while (m_position < m_text.size())
		{
			if (m_text[m_position] == ';')
				m_position = std::min(m_text.find('\n', m_position), m_text.size());
			else if (std::string_view{" \t\r\n"}.find(m_text[m_position]) != std::string_view::npos)
				++m_position;
			else
				return;
		}
	}

	std::string_view TakeUntil(std::string_view ends)
	{
		const std::size_t end = std::min(m_text.find_first_of(ends, m_position), m_text.size());
		const std::string_view taken = m_text.substr(m_position, end - m_position);
		m_position = end;
		return taken;
	}

	Record ReadRecord(int depth)
	{
		Record record;
		record.name = TakeUntil(": \t\r\n{},\"");
		if (record.name.empty() || !At(':'))
			throw std::runtime_error{std::format("FBX text has no record name at byte {}", m_position)};
		++m_position;

		// A record without values ends at its line's end.
		while (At(' ') || At('\t'))
			++m_position;
		if (!At('\r') && !At('\n') && !At('{') && !At('}') && !At(';') && m_position < m_text.size())
		{
			record.values.push_back(ReadValue());
			for (SkipSpace(); At(','); SkipSpace())
			{
				++m_position;
				SkipSpace();
				record.values.push_back(ReadValue());
			}
		}
		if (At('{'))
		{
			++m_position;
			record.hasChildList = true;
			record.children = ReadRecords(depth + 1);
			if (!At('}'))
				throw std::runtime_error{std::format("FBX record '{}' is not closed", record.name)};
			++m_position;
		}
		return record;
	}

	Value ReadValue()
	{
		if (!At('"'))
			return {kToken, std::string{TakeUntil(", \t\r\n{};")}};
		++m_position;
		Value value{'S', std::string{TakeUntil("\"")}};
		if (!At('"'))
			throw std::runtime_error{"FBX text ends inside a string"};
		++m_position;
		return value;
	}

	std::string_view m_text;
	std::size_t m_position{0};
};

class BinaryWriter
{
  public:
	BinaryWriter(std::string &out, bool isWide) : m_out{out}, m_isWide{isWide}
	{
	}

	void WriteRecord(const Record &record)
	{
		const std::size_t header = m_out.size();
		const std::size_t offsetSize = m_isWide ? sizeof(std::uint64_t) : sizeof(std::uint32_t);
		m_out.append(3 * offsetSize, '\0');
		Append(m_out, static_cast<std::uint8_t>(record.name.size()));
		m_out += record.name;

		const std::size_t valuesBegin = m_out.size();
		for (const Value &value : record.values)
		{
			m_out += value.type;
			if (value.type == 'S' || value.type == 'R')
				Append(m_out, static_cast<std::uint32_t>(value.data.size()));
			m_out += value.data;
		}
		const std::size_t valuesEnd = m_out.size();

		for (const Record &child : record.children)
			WriteRecord(child);
		if (record.hasChildList)
			WriteListEnd();

		SetOffset(header, m_out.size());
		SetOffset(header + offsetSize, record.values.size());
		SetOffset(header + 2 * offsetSize, valuesEnd - valuesBegin);
	}

	void WriteListEnd()
	{
		m_out.append(3 * (m_isWide ? sizeof(std::uint64_t) : sizeof(std::uint32_t)) + 1, '\0');
	}

  private:
	void SetOffset(std::size_t position, std::uint64_t value)
	{
		if (!m_isWide && value > std::numeric_limits<std::uint32_t>::max())
			throw std::runtime_error{"FBX file is too large for its version"};
		const std::string bytes =
		    m_isWide ? ToBytes(value) : ToBytes(static_cast<std::uint32_t>(value));
		m_out.replace(position, bytes.size(), bytes);
	}

	std::string &m_out;
	bool m_isWide;
};

void WriteAscii(std::string &out, const Record &record, std::size_t depth)
{
	out.append(depth, '\t');
	out += record.name;
	out += ':';
	for (std::size_t index = 0; index < record.values.size(); ++index)
	{
		const Value &value = record.values[index];
		out += index == 0 ? ' ' : ',';
		if (value.type == 'S')
			out += '"' + value.data + '"';
		else
			out += value.data;
	}
	if (record.hasChildList)
	{
		out += " {\n";
		for (const Record &child : record.children)
			WriteAscii(out, child, depth + 1);
		out.append(depth, '\t');
		out += '}';
	}
	out += '\n';
}

const Value &NameValue(const Record &object)
{
	if (object.values.size() < 2)
		throw std::runtime_error{std::format("FBX object '{}' has no name", object.name)};
	return object.values[1];
}
} // namespace

Record *Record::Find(std::string_view childName)
{
	const auto found = std::ranges::find(children, childName, &Record::name);
	return found == children.end() ? nullptr : &*found;
}

const Record *Record::Find(std::string_view childName) const
{
	const auto found = std::ranges::find(children, childName, &Record::name);
	return found == children.end() ? nullptr : &*found;
}

Document Document::Parse(std::string_view bytes)
{
	Document document;
	if (!bytes.starts_with(kBinaryMagic))
	{
		document.m_isAscii = true;
		AsciiReader reader{bytes};
		document.m_root.children = reader.ReadRecords(0);
		if (!reader.AtEnd())
			throw std::runtime_error{"FBX text closes a record it did not open"};
		const Record *header = document.Find("FBXHeaderExtension");
		const Record *version = header ? header->Find("FBXVersion") : nullptr;
		if (!version || version->values.empty())
			throw std::runtime_error{"not an FBX file, or one with no version"};
		document.m_version = static_cast<std::uint32_t>(ToInteger(version->values.front()));
		return document;
	}

	document.m_version = Load<std::uint32_t>(bytes, kBinaryMagic.size());
	BinaryReader reader{bytes, document.m_version >= kWideOffsetsVersion};
	(void)reader.Take(kBinaryMagic.size() + sizeof(std::uint32_t));
	while (!reader.AtEnd())
	{
		Record record;
		if (!reader.ReadRecord(record, 0))
			break;
		document.m_root.children.push_back(std::move(record));
	}

	const std::string_view footer = reader.Rest();
	if (footer.size() >= kFooterIdSize + kFooterSize)
	{
		document.m_footerId = footer.substr(0, kFooterIdSize);
		document.m_footer = footer.substr(footer.size() - kFooterSize);
	}
	return document;
}

std::string Document::Serialise() const
{
	std::string out;
	if (m_isAscii)
	{
		// Readers tell the format and its version from this first line.
		constexpr std::uint32_t kMajor = 1000;
		constexpr std::uint32_t kMinor = 100;
		constexpr std::uint32_t kPatch = 10;
		out = std::format(
		    "; FBX {}.{}.{} project file\n\n", m_version / kMajor, m_version % kMajor / kMinor,
		    m_version % kMinor / kPatch);
		for (const Record &record : m_root.children)
			WriteAscii(out, record, 0);
		return out;
	}

	out = kBinaryMagic;
	Append(out, m_version);
	BinaryWriter writer{out, m_version >= kWideOffsetsVersion};
	for (const Record &record : m_root.children)
		writer.WriteRecord(record);
	writer.WriteListEnd();
	if (!m_footer.empty())
	{
		out += m_footerId;
		out.append(kFooterAlignment - out.size() % kFooterAlignment, '\0');
		out += m_footer;
	}
	return out;
}

Value Document::MakeInt(std::int32_t value) const
{
	return m_isAscii ? Value{kToken, std::to_string(value)} : Value{'I', ToBytes(value)};
}

Value Document::MakeId(std::int64_t value) const
{
	return m_isAscii ? Value{kToken, std::to_string(value)} : Value{'L', ToBytes(value)};
}

Value Document::MakeReal(double value) const
{
	return m_isAscii ? Value{kToken, std::format("{}", value)} : Value{'D', ToBytes(value)};
}

Value Document::MakeString(std::string_view value) const
{
	std::string text{value};
	if (m_isAscii)
	{
		constexpr std::string_view kQuote{"&quot;"};
		for (std::size_t at = text.find('"'); at != std::string::npos; at = text.find('"', at))
			text.replace(at, 1, kQuote);
	}
	return {'S', std::move(text)};
}

Value Document::MakeObjectName(std::string_view name, std::string_view className) const
{
	return m_isAscii ? MakeString(std::format("{}{}{}", className, kAsciiNameSeparator, name))
	                 : MakeString(std::format("{}{}{}", name, kNameSeparator, className));
}

std::string Document::ObjectName(const Record &object) const
{
	const std::string &stored = NameValue(object).data;
	if (!m_isAscii)
		return stored.substr(0, stored.find(kNameSeparator));
	const std::size_t separator = stored.find(kAsciiNameSeparator);
	return separator == std::string::npos ? stored
	                                      : stored.substr(separator + kAsciiNameSeparator.size());
}

void Document::SetObjectName(Record &object, std::string_view name) const
{
	const std::string &stored = NameValue(object).data;
	const std::string_view separator = m_isAscii ? kAsciiNameSeparator : kNameSeparator;
	const std::size_t at = stored.find(separator);
	if (at == std::string::npos)
	{
		object.values[1] = MakeString(name);
		return;
	}
	const std::string className =
	    m_isAscii ? stored.substr(0, at) : stored.substr(at + separator.size());
	object.values[1] = MakeObjectName(name, className);
}

double ToReal(const Value &value)
{
	if (value.type == kToken)
		return ParseToken<double>(value.data);
	return WithElementType(
	    value.type, [&](auto zero) { return static_cast<double>(Load<decltype(zero)>(value.data)); });
}

std::int64_t ToInteger(const Value &value)
{
	if (value.type == kToken)
		return ParseToken<std::int64_t>(value.data);
	return WithElementType(
	    value.type,
	    [&](auto zero) { return static_cast<std::int64_t>(Load<decltype(zero)>(value.data)); });
}

void SetNumber(Value &value, double number)
{
	if (value.type == kToken)
		value.data = std::format("{}", number);
	else
		WithElementType(
		    value.type, [&](auto zero) { value.data = ToBytes(static_cast<decltype(zero)>(number)); });
}

std::vector<double> ReadArray(const Record &record)
{
	std::vector<double> numbers;
	if (const Record *list = record.Find("a"))
	{
		for (const Value &value : list->values)
			numbers.push_back(ToReal(value));
		return numbers;
	}
	if (record.values.empty())
		return numbers;

	const Value &array = record.values.front();
	const auto count = Load<std::uint32_t>(array.data);
	const auto encoding = Load<std::uint32_t>(array.data, sizeof(std::uint32_t));
	const std::string_view stored = std::string_view{array.data}.substr(3 * sizeof(std::uint32_t));
	const std::uint64_t size =
	    count * WithElementType(array.type, [](auto zero) { return std::uint64_t{sizeof(zero)}; });

	std::string inflated;
	std::string_view elements = stored;
	if (encoding == kDeflateEncoding)
	{
		if (size > stored.size() * kMaxDeflateRatio)
			throw std::runtime_error{std::format("FBX array '{}' has a bad size", record.name)};
		inflated.resize(size);
		ufbx_inflate_input input{};
		input.total_size = stored.size();
		input.data = stored.data();
		input.data_size = stored.size();
		ufbx_inflate_retain retain{};
		if (ufbx_inflate(inflated.data(), size, &input, &retain) != static_cast<std::ptrdiff_t>(size))
			throw std::runtime_error{std::format("FBX array '{}' does not decompress", record.name)};
		elements = inflated;
	}
	else if (encoding != kRawEncoding)
		throw std::runtime_error{std::format("FBX array '{}' has an unknown encoding", record.name)};

	if (size != elements.size())
		throw std::runtime_error{std::format("FBX array '{}' has a bad size", record.name)};

	numbers.reserve(count);
	WithElementType(
	    array.type,
	    [&](auto zero)
	    {
		    for (std::size_t index = 0; index < count; ++index)
			    numbers.push_back(
			        static_cast<double>(Load<decltype(zero)>(elements, index * sizeof(zero))));
	    });
	return numbers;
}

void WriteArray(Record &record, const std::vector<double> &numbers)
{
	if (Record *list = record.Find("a"))
	{
		for (std::size_t index = 0; index < numbers.size(); ++index)
			SetNumber(list->values.at(index), numbers[index]);
		return;
	}
	if (record.values.empty())
		return;

	Value &array = record.values.front();
	std::string elements;
	WithElementType(
	    array.type,
	    [&](auto zero)
	    {
		    for (const double number : numbers)
			    Append(elements, static_cast<decltype(zero)>(number));
	    });
	array.data.clear();
	Append(array.data, static_cast<std::uint32_t>(numbers.size()));
	Append(array.data, kRawEncoding);
	Append(array.data, static_cast<std::uint32_t>(elements.size()));
	array.data += elements;
}
} // namespace FbxTool::Fbx
