#pragma once

#include <QByteArray>
#include <QProcess>
#include <QString>
#include <QTemporaryFile>
#include <QTest>
#include <string_view>

// Running a real Lua interpreter on a script that a test makes. tst_luaescape checks that luaGuard
// blocks what it should.

// Runs first in every Lua script the tests generate, so that code injected by a broken literal
// raises an error instead of acting on the machine that runs the tests. It replaces each
// standard function that could start a command, read, write or delete a file, read the
// environment, load code or end Lua early by one that raises an error, and removes the package
// and debug libraries, which can load native libraries (package.loadlib, package.searchers) or
// reach package again (debug.getregistry). The scripts need none of these: they only build
// strings and print them with io.write.
//
// The interpreter can be Lua 5.2 or later, or LuaJIT, since find_program also accepts a plain
// `lua` (Lua 5.1 does not know the -E option that runLua passes). loadstring, the old name of
// load, still exists in LuaJIT and in Lua 5.2 built with its compatibility options, and accepts
// precompiled chunks too; where it does not exist, the stub is just an unused global.
inline constexpr std::string_view luaGuard = R"lua(local function blocked(name)
  return function() error('injected code ran: ' .. name, 2) end
end
os.execute = blocked('os.execute')
os.exit = blocked('os.exit')
os.getenv = blocked('os.getenv')
os.remove = blocked('os.remove')
os.rename = blocked('os.rename')
os.tmpname = blocked('os.tmpname')
io.input = blocked('io.input')
io.lines = blocked('io.lines')
io.open = blocked('io.open')
io.output = blocked('io.output')
io.popen = blocked('io.popen')
io.tmpfile = blocked('io.tmpfile')
dofile = blocked('dofile')
load = blocked('load')
loadfile = blocked('loadfile')
loadstring = blocked('loadstring')
require = blocked('require')
package = nil
debug = nil
)lua";

struct LuaResult
{
    int exitCode = -1;
    QByteArray standardOutput;
    QByteArray standardError;
};

// Runs `script` with the Lua interpreter `lua`. Uses QVERIFY, so the caller must check
// QTest::currentTestFailed() afterwards.
inline void runLua(const QString &lua, const QByteArray &script, LuaResult &result)
{
    QTemporaryFile file;
    QVERIFY(file.open());
    QCOMPARE(file.write(script), script.size());
    QVERIFY(file.flush());

    // -E: ignore LUA_INIT and other environment variables. Arguments are passed as a list.
    // Standard input is empty, so nothing in the script can wait for input.
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(lua, {QStringLiteral("-E"), file.fileName()});
    QVERIFY2(process.waitForStarted(), qPrintable(QStringLiteral("could not start %1").arg(lua)));
    QVERIFY(process.waitForFinished(60000));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    result.exitCode = process.exitCode();
    result.standardOutput = process.readAllStandardOutput();
    result.standardError = process.readAllStandardError();
}
