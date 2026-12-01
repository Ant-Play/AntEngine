#include "ScriptCompiler.h"

#include "ScriptProgram.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace Ant::GameBuild
{
    namespace
    {
        void AppendFloat(std::string& bytes, float value)
        {
            const auto bits = std::bit_cast<std::uint32_t>(value);
            for (unsigned int byte = 0; byte < 4; ++byte)
            {
                bytes.push_back(static_cast<char>((bits >> (byte * 8)) & 0xff));
            }
        }
    }

    std::string CompileScript(std::string_view source, std::string_view assetName)
    {
        using namespace Ant::Script;
        if (source.starts_with("\xef\xbb\xbf"))
        {
            source.remove_prefix(3);
        }
        auto bytecodeVersion = LegacyScriptProgramVersion;
        std::string bytes(ScriptBytecodeMagic);
        bytes.push_back(static_cast<char>(bytecodeVersion));
        std::istringstream lines{ std::string(source) };
        std::size_t lineNumber = 0;
        std::string line;
        bool readHeader = false;
        const auto fail = [&](std::string message)
        {
            throw std::runtime_error(std::string(assetName) + " line " + std::to_string(lineNumber) +
                ": " + std::move(message));
        };

        while (std::getline(lines, line))
        {
            ++lineNumber;
            if (const auto comment = line.find('#'); comment != std::string::npos)
            {
                line.resize(comment);
            }
            std::istringstream input(std::move(line));
            input.imbue(std::locale::classic());
            std::string first;
            if (!(input >> first))
            {
                continue;
            }

            std::string extra;
            if (!readHeader)
            {
                std::string version;
                if (first != "AntScript" || !(input >> version) || version != "1" || input >> extra)
                {
                    fail("expected AntScript 1 header");
                }
                readHeader = true;
                continue;
            }

            const auto event = FindScriptEvent(first);
            if (!event)
            {
                fail("invalid event '" + first + "'");
            }

            std::string op;
            float x = 0;
            float y = 0;
            float z = 0;
            if (!(input >> op))
            {
                fail("expected a native binding name");
            }
            const auto* binding = FindScriptBinding(op);
            if (binding == nullptr)
            {
                fail("unknown native binding '" + op + "'");
            }
            if (!binding->Supports(*event))
            {
                fail(op + " cannot run during " + first);
            }
            if (!(input >> x >> y >> z) || input >> extra ||
                !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            {
                fail("expected " + op + " followed by three finite numbers");
            }
            bytecodeVersion = std::max(bytecodeVersion, binding->m_MinimumVersion);
            bytes.push_back(static_cast<char>(EncodeScriptInstructionHeader(*event, binding->m_Opcode)));
            AppendFloat(bytes, x);
            AppendFloat(bytes, y);
            AppendFloat(bytes, z);
        }
        bytes[ScriptBytecodeMagic.size()] = static_cast<char>(bytecodeVersion);
        const auto program = DecodeScriptProgram(bytes);
        if (!program)
        {
            fail(program.GetError());
        }
        return bytes;
    }
}
