#pragma once

#include "core/bridge/targetbridge.h"
#include "core/issue.h"
#include "core/module.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "fakemodule.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <QObject>
#include <QString>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <string_view>
#include <vector>

// A module that answers by itself, a moment after the core has written the files, and says what a
// test wants to hear.
class AnsweringModule : public FakeModule
{
    Q_OBJECT

  public:
    using FakeModule::FakeModule;

    void apply(const hyprconfig::core::SaveReport &report) override;
    void answerNow();

    bool holdsBack = false; // until answerNow()
    hyprconfig::core::ReloadResult reload = hyprconfig::core::ReloadResult::Done;
    std::vector<hyprconfig::core::IssueCode> notices;
};

// What a target of the bench reads and writes. It outlives the target.
struct BenchFiles
{
    BenchFiles();

    QTemporaryDir folder;
    std::filesystem::path shell; // the target's file
    std::filesystem::path own;   // the one that HyprConfig writes, of the same target
    std::filesystem::path state; // of HyprConfig
    std::unique_ptr<AnsweringModule> module;
};

// A real target with real files, in a temporary folder of its own. Another program that changes
// them and all that can go wrong are up to the test.
class BenchTarget : public hyprconfig::bridge::TargetBridge
{
    Q_OBJECT

  public:
    // `schema` is the text of the schema file.
    BenchTarget(BenchFiles &files, const QString &id, const QString &title, bool untested,
                std::string_view schema);

    // The text of a file, or of none, and what another program writes to it.
    Q_INVOKABLE [[nodiscard]] QString content() const;
    Q_INVOKABLE void put(const QString &text) const;
    Q_INVOKABLE [[nodiscard]] QString ownContent() const;
    Q_INVOKABLE void putOwn(const QString &text) const;
    // The next backup can't be made.
    Q_INVOKABLE void breakBackups() const;
    // The module keeps its answer, and so the target is busy, until answer().
    Q_INVOKABLE void holdAnswer() const;
    Q_INVOKABLE void answer() const;
    // What the module says after the next saves: `notices` are codes of `Issue`.
    Q_INVOKABLE void sayAfterSaving(bool reloadWorks, const QVariantList &notices = {}) const;

  private:
    BenchFiles &m_files;
};

// Makes targets for the tests of the window. The tests get it as `Bench`.
class Bench : public QObject
{
    Q_OBJECT

  public:
    // A new target that has read `text` from its file, or found none when it is empty. `untested`:
    // its version is newer than the schema.
    Q_INVOKABLE hyprconfig::bridge::TargetBridge *
    target(const QString &text = {}, const QString &title = {}, bool untested = false);
    // A new target with one option, "the.option", on its only page. `node` is the schema of the
    // option, and `text` is what its file has: the option is the member `value` there.
    Q_INVOKABLE hyprconfig::bridge::TargetBridge *targetFor(const QVariantMap &node,
                                                            const QString &text = {});

  private:
    hyprconfig::bridge::TargetBridge *make(const QString &text, const QString &title, bool untested,
                                           std::string_view schema);

    std::vector<std::unique_ptr<BenchFiles>> m_files;
    std::vector<std::unique_ptr<BenchTarget>> m_targets;
};
