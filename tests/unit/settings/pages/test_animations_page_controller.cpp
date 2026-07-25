// SPDX-FileCopyrightText: 2026 fuddlesworth
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_animations_page_controller.cpp
 * @brief AnimationsPageController behaviour pins: path discovery,
 *        override CRUD, the batch and scoped dirty-state announcements,
 *        the path-traversal gate, the QML meta-object reachability of every
 *        name the settings QML calls, the shader-leg support gate, the
 *        stock-animation suppression mirror, the spring-slider bounds,
 *        and the simple-page scope coverage.
 *
 * Pins the file-per-path persistence model: setOverride writes one JSON
 * file under `<userProfilesDir>/<path>.json`, clearOverride deletes it,
 * resolvedProfile walks the parent chain and fills library defaults.
 * Also pins how that walk stays honest against the process-wide
 * PhosphorProfileRegistry, which a debounced watcher feeds from the same
 * directory: the user override files are read ahead of the registry, and a
 * removal runs the injected refresher so the next read is never stale.
 * The suppression-mirror slots pin `stockSuppressedEvents` (the
 * settings-side twin of the compositor's syncStockEffectSuppression
 * ownership gate) and its NOTIFY inputs.
 *
 * Uses `setUserProfilesDirOverride()` to redirect override-file I/O into
 * a tmpdir, and `IsolatedConfigGuard` where a real Settings is needed, so
 * the test never touches the real user XDG dirs.
 *
 * Companion test files:
 *   - test_animations_motion_sets.cpp      — motion-set CRUD and async discard
 *   - test_animations_presets.cpp          — the user-preset library
 *   - test_animations_shader_overrides.cpp — shader-effect overrides
 *   - test_animation_page_scope.cpp        — the page-scope root tables
 */

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaMethod>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>

#include <PhosphorAnimation/AnimationShaderRegistry.h>
#include <PhosphorAnimation/CurveRegistry.h>
#include <PhosphorAnimation/Easing.h>
#include <PhosphorAnimation/PhosphorProfileRegistry.h>
#include <PhosphorAnimation/Profile.h>
#include <PhosphorAnimation/ProfileLoader.h>
#include <PhosphorAnimation/ProfilePaths.h>
#include <PhosphorAnimation/Spring.h>

#include "config/settings.h"
#include "helpers/IsolatedConfigGuard.h"
#include "settings/pages/animationpagescope.h"
#include "settings/pages/animationspagecontroller.h"

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

QString readFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}

} // namespace

class TestAnimationsPageController : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    /// The registry-backed slots below publish a stack-local registry as the
    /// PROCESS-WIDE default. Catch a leaked publish at its source rather than
    /// as a mystery failure in whichever slot happens to run next — the same
    /// guard libs/phosphor-animation/tests/test_phosphorprofileregistry.cpp
    /// uses.
    void init()
    {
        QCOMPARE(PhosphorAnimation::PhosphorProfileRegistry::defaultRegistry(), nullptr);
    }

    // ─── Slider bounds ────────────────────────────────────────────────────

    void springBounds_areUsableSubsetOfEngineClamp()
    {
        AnimationsPageController c;
        // The engine clamps to omega ∈ [0.1, 200], zeta ∈ [0, 10]
        // (PhosphorAnimation/Spring.h). The slider exposes a deliberately
        // narrower, usable band within that clamp: above omega ~40 the spring
        // settles visually instantly, and zeta > ~4 is a barely-moving crawl;
        // zeta is floored at 0.1 so the edited spring always settles.
        QCOMPARE(c.springOmegaMin(), 1.0);
        QCOMPARE(c.springOmegaMax(), 40.0);
        QCOMPARE(c.springZetaMin(), 0.1);
        QCOMPARE(c.springZetaMax(), 4.0);

        // The slider band stays inside the engine's accepted clamp range. The
        // clamp bounds are not exported as named constants — they are literals
        // inside Spring::fromString — so they are read back OUT of the engine
        // by parsing values far outside any plausible band and seeing where it
        // pins them. Comparing against hand-copied 0.1 / 200 / 0 / 10 literals
        // would have compared the slider band to nothing at all, since the
        // QCOMPAREs above already pin the same four accessors to literals.
        using PhosphorAnimation::Spring;
        const Spring floors = Spring::fromString(QStringLiteral("spring:-1e9,-1e9"));
        const Spring ceilings = Spring::fromString(QStringLiteral("spring:1e9,1e9"));
        QVERIFY2(c.springOmegaMin() >= floors.omega, "slider omega floor is below the engine clamp");
        QVERIFY2(c.springOmegaMax() <= ceilings.omega, "slider omega ceiling is above the engine clamp");
        QVERIFY2(c.springZetaMin() >= floors.zeta, "slider zeta floor is below the engine clamp");
        QVERIFY2(c.springZetaMax() <= ceilings.zeta, "slider zeta ceiling is above the engine clamp");
    }

    // ─── Path discovery ───────────────────────────────────────────────────

    void sectionForPath_mapsTopLevelToUiSection()
    {
        AnimationsPageController c;
        // sectionForPath maps a path's top level to its UI section — which is NOT
        // always the first segment: osd/popup/panel all collapse into "overlays".
        QCOMPARE(c.sectionForPath(QStringLiteral("global")), QStringLiteral("global"));
        QCOMPARE(c.sectionForPath(QStringLiteral("editor")), QStringLiteral("editor"));
        QCOMPARE(c.sectionForPath(QStringLiteral("editor.snapIn")), QStringLiteral("editor"));
        QCOMPARE(c.sectionForPath(QStringLiteral("popup.layoutPicker.show")), QStringLiteral("overlays"));
        QCOMPARE(c.sectionForPath(QString()), QString());
    }

    void eventLabel_titleCasesCamelLeaf()
    {
        AnimationsPageController c;
        QCOMPARE(c.eventLabel(QStringLiteral("global")), QStringLiteral("Global"));
        QCOMPARE(c.eventLabel(QStringLiteral("editor.snapIn")), QStringLiteral("Snap In"));
        QCOMPARE(c.eventLabel(QStringLiteral("popup.layoutPicker")), QStringLiteral("Layout Picker"));
        QCOMPARE(c.eventLabel(QStringLiteral("popup.layoutPicker.popIn")), QStringLiteral("Pop In"));
    }

    void parentChain_walksToGlobal()
    {
        AnimationsPageController c;
        const auto chain = c.parentChain(QStringLiteral("editor.snapIn"));
        QCOMPARE(chain,
                 (QStringList{QStringLiteral("editor.snapIn"), QStringLiteral("editor"), QStringLiteral("global")}));
    }

    void parentChain_globalIsRoot()
    {
        AnimationsPageController c;
        const auto chain = c.parentChain(QStringLiteral("global"));
        QCOMPARE(chain, QStringList{QStringLiteral("global")});
    }

    void eventSections_groupsAllBuiltInPaths()
    {
        AnimationsPageController c;
        const QVariantList sections = c.eventSections();

        // Every built-in path must land in some section (no orphans).
        const QStringList paths = PhosphorAnimation::ProfilePaths::allBuiltInPaths();
        int totalListed = 0;
        QStringList allListed;
        for (const QVariant& sectionVar : sections) {
            const QVariantMap section = sectionVar.toMap();
            const QVariantList sPaths = section.value(QStringLiteral("paths")).toList();
            totalListed += sPaths.size();
            for (const QVariant& entry : sPaths) {
                allListed.append(entry.toMap().value(QStringLiteral("path")).toString());
            }
        }
        QCOMPARE(totalListed, paths.size());

        // Every listed path is a built-in path. Collected then asserted once,
        // like the `outOfScope` and `unreachable` checks further down: QVERIFY
        // aborts the whole slot, so asserting inside the loop would report only
        // the first unknown path and hide the rest, making a taxonomy widening
        // a one-at-a-time hunt.
        QStringList unknown;
        for (const QString& p : allListed) {
            if (!paths.contains(p)) {
                unknown.append(p);
            }
        }
        QVERIFY2(unknown.isEmpty(),
                 qPrintable(QStringLiteral("unknown paths in UI: ") + unknown.join(QStringLiteral(", "))));
    }

    void eventSections_categoryFlagSetForParents()
    {
        AnimationsPageController c;
        const QVariantList sections = c.eventSections();

        // Find the "editor" section's "editor" entry — it should be flagged
        // isCategory=true because editor.snapIn etc. live under it.
        bool foundEditorCategory = false;
        bool editorCategoryFlag = false;
        bool foundEditorSnapIn = false;
        bool editorSnapInCategoryFlag = true; // pessimistic default
        for (const QVariant& sectionVar : sections) {
            const QVariantMap section = sectionVar.toMap();
            if (section.value(QStringLiteral("section")).toString() != QLatin1String("editor"))
                continue;
            for (const QVariant& entry : section.value(QStringLiteral("paths")).toList()) {
                const QVariantMap m = entry.toMap();
                const QString path = m.value(QStringLiteral("path")).toString();
                if (path == QLatin1String("editor")) {
                    foundEditorCategory = true;
                    editorCategoryFlag = m.value(QStringLiteral("isCategory")).toBool();
                } else if (path == QLatin1String("editor.snapIn")) {
                    foundEditorSnapIn = true;
                    editorSnapInCategoryFlag = m.value(QStringLiteral("isCategory")).toBool();
                }
            }
        }
        QVERIFY(foundEditorCategory);
        QVERIFY(foundEditorSnapIn);
        QVERIFY2(editorCategoryFlag, "'editor' should be flagged as a category: it has children");
        QVERIFY2(!editorSnapInCategoryFlag, "'editor.snapIn' is a leaf: not a category");
    }

    // ─── QML boundary contract ────────────────────────────────────────────

    /// Every name the settings QML calls on this controller must exist on its
    /// meta-object. A plain public method is invisible to QML, and the call
    /// fails at RUNTIME with a TypeError that no build and no C++ test can
    /// see — which is exactly how a `clearOverridesUnder` call shipped from
    /// QML against a method that had no Q_INVOKABLE, silently breaking the
    /// override toggle.
    ///
    /// Two spellings are covered: the direct
    /// `settingsController.animationsPage.foo`, and a same-file alias such as
    /// RulesPage.qml's `readonly property var animationsController:
    /// settingsController.animationsPage`. Bare property reads are scraped
    /// alongside calls, since the meta-object lookup resolves either.
    ///
    /// NOT covered, stated plainly rather than left as a silent hole: the
    /// shared shader pages receive this controller as a `bridge:` binding from
    /// AnimationsShadersPage.qml and then call `bridge.foo(...)` in their own
    /// files (ShaderBrowserCard.qml, ShaderSetsPage.qml, …). Following that
    /// needs cross-file component resolution, and those same components are
    /// bound to decorationPage and snappingShadersPage elsewhere, so a blanket
    /// `bridge.` scrape would check names against the wrong controller. A
    /// guard for that belongs in a test that can construct all of them.
    /// ProfileRow.qml's pass-as-a-function-argument is out of reach for the
    /// same reason.
    void everyAnimationsPageCallFromQmlIsReachable()
    {
        static const QStringList kQmlRoots{QStringLiteral(P_SOURCE_DIR "/src/settings/qml"),
                                           QStringLiteral(P_SOURCE_DIR "/kcm")};

        // `<receiver>.<name>`, with or without a call paren. Word-boundary
        // anchored so a longer identifier ending in the receiver name cannot
        // match.
        const auto namesUsedOn = [](const QString& src, const QString& receiver) {
            QSet<QString> names;
            const QRegularExpression re(QStringLiteral("\\b%1\\.([A-Za-z_][A-Za-z0-9_]*)").arg(receiver));
            auto it = re.globalMatch(src);
            while (it.hasNext())
                names.insert(it.next().captured(1));
            return names;
        };

        // The binding must END at `animationsPage`. Without the lookahead this
        // also matched `... : settingsController.animationsPage.userPresets`,
        // aliasing a LIST rather than the controller, and then reported that
        // list's `length` as a missing controller member.
        static const QRegularExpression aliasRe(
            QStringLiteral("property\\s+var\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*:"
                           "\\s*settingsController\\.animationsPage\\s*(?![.A-Za-z0-9_])"));

        QSet<QString> used;
        int aliasesResolved = 0;
        for (const QString& rootDir : kQmlRoots) {
            QDirIterator dirIt(rootDir, QStringList{QStringLiteral("*.qml")}, QDir::Files,
                               QDirIterator::Subdirectories);
            while (dirIt.hasNext()) {
                const QString src = readFile(dirIt.next());
                used.unite(namesUsedOn(src, QStringLiteral("animationsPage")));
                auto aliasIt = aliasRe.globalMatch(src);
                while (aliasIt.hasNext()) {
                    used.unite(namesUsedOn(src, aliasIt.next().captured(1)));
                    ++aliasesResolved;
                }
            }
        }

        // Non-vacuity floors. The direct surface alone is well over a dozen
        // names, and at least one alias exists (RulesPage.qml). A collapse
        // means the scrape broke, not that the call sites went away.
        QVERIFY2(used.size() >= 15,
                 qPrintable(QStringLiteral("scraped only %1 animationsPage names from the QML tree").arg(used.size())));
        QVERIFY2(aliasesResolved >= 1, "no same-file alias was resolved — the alias leg is checking nothing");

        AnimationsPageController c;
        const QMetaObject* meta = c.metaObject();
        QStringList unreachable;
        for (const QString& name : used) {
            const QByteArray raw = name.toUtf8();
            if (meta->indexOfProperty(raw.constData()) >= 0)
                continue;
            // By NAME, not signature: indexOfMethod needs an exact parameter
            // list, and QML reaches these through every overload.
            bool found = false;
            for (int i = 0; i < meta->methodCount() && !found; ++i)
                found = meta->method(i).name() == raw;
            if (!found)
                unreachable.append(name);
        }
        QVERIFY2(unreachable.isEmpty(),
                 qPrintable(QStringLiteral("QML calls these, but they are absent from the meta-object "
                                           "(missing Q_INVOKABLE / Q_PROPERTY): %1")
                                .arg(unreachable.join(QStringLiteral(", ")))));
    }

    // ─── Simple-page scope contract ───────────────────────────────────────

    /// Every event card on AnimationsSimplePage.qml must fall inside the
    /// `animations-simple` scope in animationpagescope.cpp. That scope drives
    /// the page's Reset, Discard and dirty walk, so a card whose path is not
    /// under one of the scope's roots is silently exempt from all three: the
    /// user edits it, the page reports itself clean, and Reset leaves it set.
    ///
    /// Mirror paths are held to the same contract. A mirror receives every
    /// write the primary does (AnimationEventCard's group writers loop
    /// `_writePaths`), so it is exactly as dependent on the scope's roots: a
    /// mirror declared outside them would be edited by the page, reported clean
    /// by it, and survive its Reset.
    ///
    /// The two lists were previously held together by a comment alone. This
    /// reads the QML as TEXT (no Qt Quick engine, no page construction) and
    /// pulls the eventPath and mirrorPaths literals straight out of the
    /// eventModel, so adding a card or a mirror there without widening the
    /// scope fails here.
    ///
    /// Scope limit, stated plainly: the parse sees `"eventPath": "…"` and
    /// `"mirrorPaths": [ … ]` string literals only. A path that came from a JS
    /// expression or a property reference would not be seen, and the page has
    /// never used one. The count guards below are what stop a rewrite in that
    /// style from turning this into a test that asserts nothing.
    void simpleScopeCoversEverySimplePageCard()
    {
        const QString qmlPath =
            QStringLiteral(P_SOURCE_DIR "/src/settings/qml/pages/animations/AnimationsSimplePage.qml");
        const QString src = readFile(qmlPath);
        QVERIFY2(!src.isEmpty(), qPrintable(QStringLiteral("could not read ") + qmlPath));

        static const QRegularExpression re(QStringLiteral("\"eventPath\"\\s*:\\s*\"([^\"]+)\""));
        QStringList cardPaths;
        auto it = re.globalMatch(src);
        while (it.hasNext())
            cardPaths.append(it.next().captured(1));

        // The page hosts five grouped cards today. A drop below that means the
        // regex or the file stopped matching rather than that a card was
        // removed, and the loop below would then pass vacuously.
        QVERIFY2(cardPaths.size() >= 5,
                 qPrintable(QStringLiteral("parsed only %1 eventPath literals from AnimationsSimplePage.qml")
                                .arg(cardPaths.size())));

        // Mirrors: pull each `"mirrorPaths": [...]` array body, then the string
        // literals inside it. Checked against the same scope and reported
        // through the same list as the primaries, since the consequence of an
        // out-of-scope mirror is identical.
        static const QRegularExpression mirrorArrayRe(QStringLiteral("\"mirrorPaths\"\\s*:\\s*\\[([^\\]]*)\\]"));
        static const QRegularExpression mirrorEntryRe(QStringLiteral("\"([^\"]+)\""));
        QStringList mirrorPaths;
        auto arrayIt = mirrorArrayRe.globalMatch(src);
        while (arrayIt.hasNext()) {
            const QString body = arrayIt.next().captured(1);
            auto entryIt = mirrorEntryRe.globalMatch(body);
            while (entryIt.hasNext())
                mirrorPaths.append(entryIt.next().captured(1));
        }

        // One mirror on the page today (the combined opened & closed card). Its
        // own non-vacuity floor, so a rewrite that stopped matching mirrors
        // fails here rather than silently checking the primaries alone.
        QVERIFY2(mirrorPaths.size() >= 1,
                 qPrintable(QStringLiteral("parsed only %1 mirrorPaths literals from AnimationsSimplePage.qml")
                                .arg(mirrorPaths.size())));
        cardPaths.append(mirrorPaths);

        const AnimationPageScope scope = animationPageScope(QStringLiteral("animations-simple"));
        QCOMPARE(scope.kind, AnimationPageScope::EventSubtree);
        // Collected rather than QVERIFY'd per row: a QVERIFY failure aborts the
        // slot, so the first out-of-scope card would hide every other one and
        // widening the scope would turn into a one-at-a-time hunt.
        QStringList outOfScope;
        for (const QString& path : cardPaths) {
            if (!animationPathInScope(path, scope))
                outOfScope.append(path);
        }
        QVERIFY2(outOfScope.isEmpty(),
                 qPrintable(QStringLiteral("simple-page cards outside the animations-simple scope: ")
                            + outOfScope.join(QLatin1String(", "))));
    }

    // ─── Override CRUD ────────────────────────────────────────────────────

    void setOverride_writesFileWithNameField()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QSignalSpy spy(&c, &AnimationsPageController::overrideChanged);

        QVariantMap profile;
        profile.insert(QStringLiteral("duration"), 250);
        profile.insert(QStringLiteral("curve"), QStringLiteral("0.33,1,0.68,1"));
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), profile));

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(0).toString(), QStringLiteral("editor.snapIn"));

        const QString filePath = tmp.path() + QStringLiteral("/editor.snapIn.json");
        QVERIFY(QFileInfo::exists(filePath));

        // Verify the on-disk shape: name field present, Profile fields preserved.
        const auto doc = QJsonDocument::fromJson(readFile(filePath).toUtf8());
        QVERIFY(doc.isObject());
        const QJsonObject obj = doc.object();
        QCOMPARE(obj.value(QStringLiteral("name")).toString(), QStringLiteral("editor.snapIn"));
        QCOMPARE(obj.value(QStringLiteral("duration")).toInt(), 250);
        QCOMPARE(obj.value(QStringLiteral("curve")).toString(), QStringLiteral("0.33,1,0.68,1"));
    }

    void hasOverride_reflectsFileExistence()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QVERIFY(!c.hasOverride(QStringLiteral("editor.snapIn")));
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 200}}));
        QVERIFY(c.hasOverride(QStringLiteral("editor.snapIn")));
    }

    void rawProfile_roundTripsProfileFieldsStripsName()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QVariantMap input;
        input.insert(QStringLiteral("duration"), 175);
        input.insert(QStringLiteral("minDistance"), 8);
        // Caller-supplied `name` must be overwritten — rawProfile strips
        // `name` on read, so the only way this round-trips is if the
        // controller stamps the path on write.
        input.insert(QStringLiteral("name"), QStringLiteral("garbage"));
        QVERIFY(c.setOverride(QStringLiteral("osd.show"), input));

        const QVariantMap raw = c.rawProfile(QStringLiteral("osd.show"));
        QVERIFY(!raw.contains(QStringLiteral("name")));
        QCOMPARE(raw.value(QStringLiteral("duration")).toInt(), 175);
        QCOMPARE(raw.value(QStringLiteral("minDistance")).toInt(), 8);
    }

    void clearOverride_removesFileAndEmits()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QVERIFY(c.setOverride(QStringLiteral("osd.show"), {{QStringLiteral("duration"), 200}}));
        QVERIFY(c.hasOverride(QStringLiteral("osd.show")));

        QSignalSpy spy(&c, &AnimationsPageController::overrideChanged);
        QVERIFY(c.clearOverride(QStringLiteral("osd.show")));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(0).toString(), QStringLiteral("osd.show"));
        QVERIFY(!c.hasOverride(QStringLiteral("osd.show")));
    }

    void clearOverride_noFileReturnsFalseNoSignal()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QSignalSpy spy(&c, &AnimationsPageController::overrideChanged);
        QVERIFY(!c.clearOverride(QStringLiteral("editor.snapIn")));
        QCOMPARE(spy.count(), 0);
    }

    void setOverride_emptyPathRejected()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QSignalSpy spy(&c, &AnimationsPageController::overrideChanged);
        QVERIFY(!c.setOverride(QString(), {{QStringLiteral("duration"), 100}}));
        QCOMPARE(spy.count(), 0);
    }

    // Backs the per-page "Reset to defaults" on the animation pages: clears
    // every per-event override file, returning them to built-in defaults.
    void clearAllOverrides_removesEveryOverrideFile()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        const QVariantMap profile{{QStringLiteral("duration"), 250},
                                  {QStringLiteral("curve"), QStringLiteral("0.33,1,0.68,1")}};
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), profile));
        QVERIFY(c.setOverride(QStringLiteral("osd.show"), profile));
        QVERIFY(c.hasOverride(QStringLiteral("editor.snapIn")));
        QVERIFY(c.hasOverride(QStringLiteral("osd.show")));

        QCOMPARE(c.clearAllOverrides(), 2);
        QVERIFY(!c.hasOverride(QStringLiteral("editor.snapIn")));
        QVERIFY(!c.hasOverride(QStringLiteral("osd.show")));
        // Nothing left — a second sweep removes zero files.
        QCOMPARE(c.clearAllOverrides(), 0);
    }

    // Per-page kebab Reset: clearing ONE surface's scope must leave every other
    // surface's override files standing (the cross-page-isolation bug fix).
    void clearOverridesUnder_clearsOnlyScopedFiles()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        const QVariantMap profile{{QStringLiteral("duration"), 250}};
        QVERIFY(c.setOverride(QStringLiteral("osd.show"), profile));
        QVERIFY(c.setOverride(QStringLiteral("window.appearance.open"), profile));

        // Scope = the OSDs page (osd + its leaves). window.* must survive.
        const QStringList osdScope{QStringLiteral("osd"), QStringLiteral("osd.show"), QStringLiteral("osd.pop"),
                                   QStringLiteral("osd.hide")};
        QCOMPARE(c.clearOverridesUnder(osdScope), 1);
        QVERIFY(!c.hasOverride(QStringLiteral("osd.show")));
        QVERIFY(c.hasOverride(QStringLiteral("window.appearance.open")));
        // Re-running over the same scope now clears nothing.
        QCOMPARE(c.clearOverridesUnder(osdScope), 0);
    }

    // Per-page kebab Discard: reverting ONE surface's scope restores only that
    // surface's files and leaves the others staged (still pending).
    void revertPendingUnder_restoresOnlyScopedFiles()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        const QVariantMap profile{{QStringLiteral("duration"), 250}};
        QVERIFY(c.setOverride(QStringLiteral("osd.show"), profile));
        QVERIFY(c.setOverride(QStringLiteral("window.appearance.open"), profile));
        QVERIFY(c.hasPendingChanges());

        const QStringList osdScope{QStringLiteral("osd"), QStringLiteral("osd.show"), QStringLiteral("osd.pop"),
                                   QStringLiteral("osd.hide")};
        const QStringList windowScope{QStringLiteral("window.appearance"), QStringLiteral("window.appearance.open")};

        // The OSD file did not exist before this session, so reverting removes it;
        // the window edit stays pending and on disk.
        QVERIFY(c.revertPendingUnder(osdScope));
        QVERIFY(!c.hasOverride(QStringLiteral("osd.show")));
        QVERIFY(!c.hasScopedPendingFiles(osdScope));
        QVERIFY(c.hasOverride(QStringLiteral("window.appearance.open")));
        QVERIFY(c.hasScopedPendingFiles(windowScope));
        QVERIFY(c.hasPendingChanges());
    }

    /// A batch clear announces its NET dirty state, never an intermediate one.
    ///
    /// The trap: the first path's staged snapshot is a phantom ("was absent"),
    /// so removing it empties the snapshot map and flips the page clean; a
    /// later path in the same batch then stages a REAL snapshot and the page
    /// ends dirty again. If the flip mid-loop is announced, the last thing the
    /// page heard is "clean" while there is still an edit to discard — the
    /// unsaved-changes footer disappears with restorable content behind it.
    /// The endpoints are equal, so no terminal signal corrects it.
    void batchClearAnnouncesTheNetDirtyStateNotAnIntermediateOne()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        // Staged this session, so its snapshot is "was absent" and removing it
        // drops the entry.
        QVERIFY(c.setOverride(QStringLiteral("global"), {{QStringLiteral("duration"), 300}}));
        // Placed directly on disk: pre-existing, unstaged, so clearing it
        // stages a real snapshot the user can still discard back.
        QFile prior(tmp.path() + QStringLiteral("/editor.snapIn.json"));
        QVERIFY(prior.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(prior.write(QByteArrayLiteral(R"({"name":"editor.snapIn","duration":250})")) > 0);
        prior.close();

        // pendingChangesChanged carries no payload, so record the state the
        // page would read at each emission and check the LAST one.
        QList<bool> announced;
        connect(&c, &AnimationsPageController::pendingChangesChanged, &c, [&c, &announced]() {
            announced.append(c.hasPendingChanges());
        });

        // Explicit path order: the phantom first, the real snapshot second.
        QCOMPARE(c.clearOverridesUnder(QStringList{QStringLiteral("global"), QStringLiteral("editor.snapIn")}), 2);

        QVERIFY(c.hasPendingChanges());
        // Whatever was announced, the last of it must describe where the batch
        // actually ended. Endpoints match here (dirty → dirty), so the correct
        // behaviour is to say nothing at all.
        QVERIFY2(announced.isEmpty(), "a batch that started and ended dirty announced an intermediate flip");

        // Second scenario, endpoints DIFFERING, so a signal IS owed. Without
        // this leg the assertion above would also pass if the batch stopped
        // announcing anything at all. Start from clean: discard the staged
        // edit above, then stage one fresh override whose snapshot is a
        // phantom, so clearing it empties the map and ends the batch clean.
        QVERIFY(c.revertPending());
        QVERIFY(!c.hasPendingChanges());
        QVERIFY(c.setOverride(QStringLiteral("osd.show"), {{QStringLiteral("duration"), 400}}));
        QVERIFY(c.hasPendingChanges());

        announced.clear();
        QCOMPARE(c.clearOverridesUnder(QStringList{QStringLiteral("osd.show")}), 1);
        QVERIFY(!c.hasPendingChanges());
        QCOMPARE(announced.size(), 1);
        QCOMPARE(announced.last(), false);
    }

    // hasScopedPendingFiles reports the file half of a per-page dirty check and
    // must ignore edits outside the queried scope.
    void hasScopedPendingFiles_reflectsOnlyScope()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        const QStringList osdScope{QStringLiteral("osd"), QStringLiteral("osd.show")};
        const QStringList editorScope{QStringLiteral("editor"), QStringLiteral("editor.snapIn")};

        QVERIFY(!c.hasScopedPendingFiles(osdScope));
        QVERIFY(c.setOverride(QStringLiteral("osd.show"), {{QStringLiteral("duration"), 100}}));
        QVERIFY(c.hasScopedPendingFiles(osdScope));
        QVERIFY(!c.hasScopedPendingFiles(editorScope));
    }

    // ─── Effective resolution ─────────────────────────────────────────────

    void resolvedProfileSeedsTheRootFromGlobalSettings()
    {
        // The Global settings seed sits at the ROOT of the inheritance chain,
        // below every user-authored profile. Every other resolvedProfile test
        // constructs the controller with no ISettings, so the seed is skipped
        // entirely and the suite stayed green through the whole of it.
        //
        // All FIVE seeded fields are asserted, not just minDistance. The seed
        // was written once for duration+curve alone and had to be widened when
        // the other three were found resolving to library defaults while the
        // daemon animated with the user's value; a test that pinned one field
        // would let any of the other four be dropped again silently. duration
        // and curve in particular are exactly what the simple page's lead
        // GlobalTimingDefaultsCard drives.
        IsolatedConfigGuard guard;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Settings s;
        s.setAnimationDuration(275);
        s.setAnimationEasingCurve(QStringLiteral("0.10,0.20,0.30,0.40"));
        s.setAnimationMinDistance(123);
        s.setAnimationSequenceMode(int(PhosphorAnimation::SequenceMode::Cascade));
        s.setAnimationStaggerInterval(55);
        AnimationsPageController c(nullptr, &s);
        c.setUserProfilesDirOverride(tmp.path());

        // Every value above must differ from the library default it would fall
        // back to, or the assertions below would pass with the seed deleted.
        // Asserted rather than assumed: a later change to a Default* constant
        // could quietly turn one of these rows into a tautology.
        using P = PhosphorAnimation::Profile;
        QVERIFY(s.animationDuration() != int(P::DefaultDuration));
        QVERIFY(s.animationEasingCurve() != PhosphorAnimation::Easing().toString());
        QVERIFY(s.animationMinDistance() != P::DefaultMinDistance);
        QVERIFY(s.animationSequenceMode() != int(P::DefaultSequenceMode));
        QVERIFY(s.animationStaggerInterval() != P::DefaultStaggerInterval);

        // No override anywhere on the chain: each settings value reaches the
        // leaf instead of the library default. Compared against the Settings
        // getter rather than the literal written above so a setter-side clamp
        // or canonicalisation cannot turn a real mismatch into a test failure
        // that says nothing about the seed.
        const QVariantMap seeded = c.resolvedProfile(QStringLiteral("editor.snapIn"));
        QCOMPARE(seeded.value(QStringLiteral("duration")).toInt(), s.animationDuration());
        QCOMPARE(seeded.value(QStringLiteral("curve")).toString(), s.animationEasingCurve());
        QCOMPARE(seeded.value(QStringLiteral("minDistance")).toInt(), s.animationMinDistance());
        QCOMPARE(seeded.value(QStringLiteral("sequenceMode")).toInt(), s.animationSequenceMode());
        QCOMPARE(seeded.value(QStringLiteral("staggerInterval")).toInt(), s.animationStaggerInterval());

        // A real override at the leaf still wins for EVERY seeded field: the
        // seed is LOWEST precedence, so mergeMissingFields must never
        // overwrite it. Each value differs from both the settings value above
        // and the library default.
        QVERIFY(
            c.setOverride(QStringLiteral("editor.snapIn"),
                          QVariantMap{{QStringLiteral("duration"), 611},
                                      {QStringLiteral("curve"), QStringLiteral("spring:14.0,0.6")},
                                      {QStringLiteral("minDistance"), 7},
                                      {QStringLiteral("sequenceMode"), int(PhosphorAnimation::SequenceMode::AllAtOnce)},
                                      {QStringLiteral("staggerInterval"), 91}}));
        const QVariantMap overridden = c.resolvedProfile(QStringLiteral("editor.snapIn"));
        QCOMPARE(overridden.value(QStringLiteral("duration")).toInt(), 611);
        QCOMPARE(overridden.value(QStringLiteral("curve")).toString(), QStringLiteral("spring:14.0,0.6"));
        QCOMPARE(overridden.value(QStringLiteral("minDistance")).toInt(), 7);
        QCOMPARE(overridden.value(QStringLiteral("sequenceMode")).toInt(),
                 int(PhosphorAnimation::SequenceMode::AllAtOnce));
        QCOMPARE(overridden.value(QStringLiteral("staggerInterval")).toInt(), 91);
    }

    /// The profiles directory is a filesystem boundary a user can hand-place
    /// anything at, and the disk-first resolve reads it without going through
    /// `Profile::fromJson`. Every field that fromJson would reject has to be
    /// resolved the same way HERE, or the settings app shows a value the daemon
    /// will never animate.
    ///
    /// Drop-versus-substitute is the load-bearing distinction and is asserted
    /// separately per field, because `mergeMissingFields` only fills keys that
    /// are ABSENT: dropping a key lets the ancestor's value through, while
    /// substituting the library default blocks inheritance at this level.
    void resolvedProfile_rejectsFieldsProfileFromJsonWouldReject_data()
    {
        using P = PhosphorAnimation::Profile;
        QTest::addColumn<QByteArray>("field");
        QTest::addColumn<QByteArray>("leafJson");
        QTest::addColumn<QVariant>("parentValue");
        QTest::addColumn<QVariant>("expectedResolved");
        QTest::addColumn<bool>("leafOwnsField");

        const QByteArray kDur = QByteArrayLiteral("duration");
        const QByteArray kMin = QByteArrayLiteral("minDistance");
        const QByteArray kStag = QByteArrayLiteral("staggerInterval");
        const QByteArray kCurve = QByteArrayLiteral("curve");
        const QByteArray kPreset = QByteArrayLiteral("presetName");
        const QVariant kParentCurve = QVariant(QStringLiteral("0.4,0,0.2,1"));

        // ── duration: out-of-range NUMBERS are dropped, so the parent shows ──
        QTest::newRow("duration negative")
            << kDur << QByteArrayLiteral(R"({"duration":-50})") << QVariant(123) << QVariant(123) << false;
        QTest::newRow("duration zero") << kDur << QByteArrayLiteral(R"({"duration":0})") << QVariant(123)
                                       << QVariant(123) << false;
        QTest::newRow("duration over max")
            << kDur << QByteArrayLiteral(R"({"duration":1e9})") << QVariant(123) << QVariant(123) << false;
        QTest::newRow("duration astronomical")
            << kDur << QByteArrayLiteral(R"({"duration":1e300})") << QVariant(123) << QVariant(123) << false;

        // A NON-NUMBER is dropped too, and both sides type-check to make that
        // so.
        //
        // These two duration rows do NOT pin the type check, though — they ride
        // the range check. A JSON string or bool coerces to 0, and 0 fails
        // duration's `> 0` bound, so they resolve to the parent with or without
        // the `isDouble()` guard. The rows that actually pin it in THIS
        // translation unit are `minDistance string` and `stagger string`, whose
        // bounds admit 0. The library-side guard has its own coverage in
        // libs/phosphor-animation/tests/test_profile.cpp
        // (testFromJsonLeavesNonNumericFieldsUnset). Keep these two rows: the
        // behaviour they assert is still correct, only the rationale was wrong.
        QTest::newRow("duration string") << kDur << QByteArrayLiteral(R"({"duration":"900"})") << QVariant(123)
                                         << QVariant(123) << false;
        QTest::newRow("duration bool") << kDur << QByteArrayLiteral(R"({"duration":true})") << QVariant(123)
                                       << QVariant(123) << false;
        QTest::newRow("duration valid") << kDur << QByteArrayLiteral(R"({"duration":900})") << QVariant(123)
                                        << QVariant(900) << true;
        // The accepted side of duration's shared bound, for the same reason as
        // the minDistance cap row below.
        QTest::newRow("duration at the domain cap") << kDur << QByteArrayLiteral(R"({"duration":3600000})")
                                                    << QVariant(123) << QVariant(int(P::MaxDurationMs)) << true;

        // ── minDistance: same split. The 1e300 row pins the bound-before-round
        // guard — `qRound` on an unbounded finite double is undefined
        // behaviour, so the value must be rejected by RANGE first.
        QTest::newRow("minDistance negative")
            << kMin << QByteArrayLiteral(R"({"minDistance":-5})") << QVariant(7) << QVariant(7) << false;
        // The bound both sides share. Before this row the two disagreed: the
        // library capped at MaxMinDistancePx while the settings mirror still
        // capped at INT_MAX, so a hand-placed 200000 showed in the card and
        // blocked inheritance while the daemon dropped it.
        QTest::newRow("minDistance over the domain cap")
            << kMin << QByteArrayLiteral(R"({"minDistance":200000})") << QVariant(7) << QVariant(7) << false;
        QTest::newRow("minDistance astronomical")
            << kMin << QByteArrayLiteral(R"({"minDistance":1e300})") << QVariant(7) << QVariant(7) << false;
        QTest::newRow("minDistance string")
            << kMin << QByteArrayLiteral(R"({"minDistance":"5"})") << QVariant(7) << QVariant(7) << false;
        QTest::newRow("minDistance valid")
            << kMin << QByteArrayLiteral(R"({"minDistance":5})") << QVariant(7) << QVariant(5) << true;
        // The ACCEPTED side of the shared bound. Without it, flipping either
        // implementation's `<=` to `<` rejects exactly MaxMinDistancePx on one
        // side only, and every other row still passes.
        QTest::newRow("minDistance at the domain cap") << kMin << QByteArrayLiteral(R"({"minDistance":100000})")
                                                       << QVariant(7) << QVariant(int(P::MaxMinDistancePx)) << true;

        // ── staggerInterval ─────────────────────────────────────────────────
        QTest::newRow("stagger negative")
            << kStag << QByteArrayLiteral(R"({"staggerInterval":-1})") << QVariant(40) << QVariant(40) << false;
        QTest::newRow("stagger over max")
            << kStag << QByteArrayLiteral(R"({"staggerInterval":1e9})") << QVariant(40) << QVariant(40) << false;
        QTest::newRow("stagger string") << kStag << QByteArrayLiteral(R"({"staggerInterval":"20"})") << QVariant(40)
                                        << QVariant(40) << false;
        QTest::newRow("stagger valid") << kStag << QByteArrayLiteral(R"({"staggerInterval":20})") << QVariant(40)
                                       << QVariant(20) << true;

        // ── curve ───────────────────────────────────────────────────────────
        // A non-string is dropped, matching fromJson (whose `toString()` yields
        // empty and leaves the field unset).
        QTest::newRow("curve non-string")
            << kCurve << QByteArrayLiteral(R"({"curve":42})") << kParentCurve << kParentCurve << false;
        // The one deliberate divergence from fromJson, pinned so nobody "fixes"
        // it without reading why: an unresolvable-but-string spec is KEPT here,
        // because resolving it needs a CurveRegistry this translation unit does
        // not have, and dropping every unresolvable spec would drop legitimate
        // user-authored curves too. See `sanitizedProfileMap`.
        QTest::newRow("curve unresolvable string") << kCurve << QByteArrayLiteral(R"({"curve":"srping:14,0.6"})")
                                                   << kParentCurve << QVariant(QStringLiteral("srping:14,0.6")) << true;
        QTest::newRow("curve valid") << kCurve << QByteArrayLiteral(R"({"curve":"0.1,0,0.9,1"})") << kParentCurve
                                     << QVariant(QStringLiteral("0.1,0,0.9,1")) << true;

        // ── presetName ──────────────────────────────────────────────────────
        // Guarded on isString() for fromJson's reason: `toString()` on a
        // non-string engages the optional with an EMPTY value, and
        // engaged-empty means "explicit empty override", not "inherit".
        QTest::newRow("presetName non-string")
            << kPreset << QByteArrayLiteral(R"({"presetName":42})") << QVariant(QStringLiteral("Snappy"))
            << QVariant(QStringLiteral("Snappy")) << false;
        QTest::newRow("presetName valid")
            << kPreset << QByteArrayLiteral(R"({"presetName":"Gentle"})") << QVariant(QStringLiteral("Snappy"))
            << QVariant(QStringLiteral("Gentle")) << true;
    }

    void resolvedProfile_rejectsFieldsProfileFromJsonWouldReject()
    {
        QFETCH(QByteArray, field);
        QFETCH(QByteArray, leafJson);
        QFETCH(QVariant, parentValue);
        QFETCH(QVariant, expectedResolved);
        QFETCH(bool, leafOwnsField);

        const QString key = QString::fromUtf8(field);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        // The parent carries a value the leaf can fall back to, so "rejected"
        // and "kept" produce visibly different results.
        QVERIFY(c.setOverride(QStringLiteral("editor"), {{key, parentValue}}));

        QFile leaf(tmp.path() + QStringLiteral("/editor.snapIn.json"));
        QVERIFY(leaf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(leaf.write(leafJson), qint64(leafJson.size()));
        leaf.close();

        const QVariant resolved = c.resolvedProfile(QStringLiteral("editor.snapIn")).value(key);
        if (expectedResolved.typeId() == QMetaType::QString) {
            QCOMPARE(resolved.toString(), expectedResolved.toString());
        } else {
            QCOMPARE(resolved.toInt(), expectedResolved.toInt());
        }

        // rawProfile is normalised on the same terms, so a card reports field
        // ownership the same way the resolve does — no live revert link beside
        // a value the event does not actually own.
        QCOMPARE(c.rawProfile(QStringLiteral("editor.snapIn")).contains(key), leafOwnsField);
    }

    /// `sequenceMode` is the one field `Profile::fromJson` SUBSTITUTES rather
    /// than leaves unset, so an unknown enumerator must block inheritance at the
    /// library default instead of falling through to the parent's mode. Getting
    /// this backwards is invisible until a cascade animation plays wrong.
    void resolvedProfile_unknownSequenceModeSubstitutesRatherThanInherits()
    {
        using P = PhosphorAnimation::Profile;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        // Parent asks for Cascade; the leaf's mode is nonsense.
        QVERIFY(c.setOverride(QStringLiteral("editor"),
                              {{QStringLiteral("sequenceMode"), int(PhosphorAnimation::SequenceMode::Cascade)}}));
        const QByteArray leafJson = QByteArrayLiteral(R"({"name":"editor.snapIn","sequenceMode":7})");
        QFile leaf(tmp.path() + QStringLiteral("/editor.snapIn.json"));
        QVERIFY(leaf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(leaf.write(leafJson), qint64(leafJson.size()));
        leaf.close();

        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("sequenceMode")).toInt(),
                 int(P::DefaultSequenceMode));
        QVERIFY(int(P::DefaultSequenceMode) != int(PhosphorAnimation::SequenceMode::Cascade));
    }

    void resolvedProfile_unsetReturnsLibraryDefaults()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        // No registry, no files. Walk falls through to library defaults.
        const QVariantMap resolved = c.resolvedProfile(QStringLiteral("editor.snapIn"));
        using P = PhosphorAnimation::Profile;
        QCOMPARE(resolved.value(QStringLiteral("duration")).toDouble(), P::DefaultDuration);
        QCOMPARE(resolved.value(QStringLiteral("minDistance")).toInt(), P::DefaultMinDistance);
        QCOMPARE(resolved.value(QStringLiteral("sequenceMode")).toInt(), int(P::DefaultSequenceMode));
        QCOMPARE(resolved.value(QStringLiteral("staggerInterval")).toInt(), P::DefaultStaggerInterval);
    }

    void resolvedProfile_walksParentChain()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        // Override the parent (editor) but not the leaf (editor.snapIn). The
        // leaf must inherit the parent's duration via walk-up.
        QVERIFY(c.setOverride(QStringLiteral("editor"), {{QStringLiteral("duration"), 222}}));

        const QVariantMap resolved = c.resolvedProfile(QStringLiteral("editor.snapIn"));
        QCOMPARE(resolved.value(QStringLiteral("duration")).toInt(), 222);
    }

    void resolvedProfile_leafOverridesParent()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QVERIFY(c.setOverride(QStringLiteral("editor"), {{QStringLiteral("duration"), 100}}));
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 333}}));

        const QVariantMap resolved = c.resolvedProfile(QStringLiteral("editor.snapIn"));
        QCOMPARE(resolved.value(QStringLiteral("duration")).toInt(), 333);
    }

    void resolvedProfile_partialLeafFillsFromParentAndDefaults()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        // Parent supplies curve only; leaf supplies duration only.
        // Resolved should have BOTH from their respective sources, plus
        // library defaults for everything else.
        QVERIFY(
            c.setOverride(QStringLiteral("editor"), {{QStringLiteral("curve"), QStringLiteral("spring:14.0,0.6")}}));
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 444}}));

        const QVariantMap resolved = c.resolvedProfile(QStringLiteral("editor.snapIn"));
        QCOMPARE(resolved.value(QStringLiteral("duration")).toInt(), 444);
        QCOMPARE(resolved.value(QStringLiteral("curve")).toString(), QStringLiteral("spring:14.0,0.6"));
        // Library default for the unspecified field:
        QCOMPARE(resolved.value(QStringLiteral("minDistance")).toInt(), PhosphorAnimation::Profile::DefaultMinDistance);
    }

    /// The settings app resolves against a registry fed by a ProfileLoader
    /// watching the very directory this controller writes, and that watch is
    /// debounced by 50 ms with no rescan signal reaching the open page.
    /// Everything the controller mutates therefore has to be visible to the
    /// NEXT read it serves, without waiting for the watch:
    ///
    ///   * a write is covered by reading the user files ahead of the registry
    ///   * a delete has nothing left on disk to outrank the stale entry, so
    ///     the controller forces the loader to catch up first
    ///
    /// The delete half is the reported bug: the revert link removed the
    /// file, the registry kept serving the removed duration, and the control
    /// did not move until the settings app was restarted.
    void mutationsAreVisibleToTheNextResolveDespiteTheDebouncedWatch()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        PhosphorAnimation::CurveRegistry curves;
        PhosphorAnimation::PhosphorProfileRegistry registry;
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(&registry);
        // Unpublish before the registry leaves scope: the static default is
        // process-wide and a dangling pointer would outlive this test.
        const auto unpublish = qScopeGuard([]() {
            PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        });
        PhosphorAnimation::ProfileLoader loader(registry, curves, QStringLiteral("test-user-profiles"));
        loader.loadFromDirectory(tmp.path(), PhosphorAnimation::LiveReload::On);
        // What main.cpp injects.
        c.setProfileStoreRefresher([&loader]() {
            loader.rescanNow();
        });

        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 777}}));
        // Stand in for the debounce landing: from here the registry holds 777
        // and knows nothing of what follows until it is told. Unwrapped step by
        // step — a bare .value().duration.value() would throw out of the test
        // binary on a regression instead of failing with a readable diff.
        loader.rescanNow();
        const auto seeded = registry.resolve(QStringLiteral("editor.snapIn"));
        QVERIFY(seeded.has_value());
        QVERIFY(seeded->duration.has_value());
        QCOMPARE(seeded->duration.value(), 777);

        // A second write lands on disk while the registry still holds 777.
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 888}}));
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toInt(), 888);

        // Revert the leaf: the file goes, so the leaf must fall through to
        // the parent chain rather than to the entry the registry was holding.
        QVERIFY(c.setOverride(QStringLiteral("editor"), {{QStringLiteral("duration"), 123}}));
        QVERIFY(c.clearOverride(QStringLiteral("editor.snapIn")));
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toInt(), 123);
    }

    /// clearOverride is not the only path that removes an override file: the
    /// scoped discard, the bulk clears, and BOTH global discards (the
    /// synchronous one and the async worker the UI actually dispatches) all
    /// do, and each carries the same hazard — the file is gone, so nothing on
    /// disk outranks the entry the registry is still holding. Each leg below
    /// is a distinct `refreshProfileStore()` call site, seeded with its own
    /// stale registry value; deleting any one of the four fails this test.
    void everyBatchRemovalPathRefreshesTheProfileStore()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        PhosphorAnimation::CurveRegistry curves;
        PhosphorAnimation::PhosphorProfileRegistry registry;
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(&registry);
        const auto unpublish = qScopeGuard([]() {
            PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        });
        PhosphorAnimation::ProfileLoader loader(registry, curves, QStringLiteral("test-user-profiles"));
        loader.loadFromDirectory(tmp.path(), PhosphorAnimation::LiveReload::On);
        c.setProfileStoreRefresher([&loader]() {
            loader.rescanNow();
        });

        // The parent holds the value each leg must fall back to.
        QVERIFY(c.setOverride(QStringLiteral("editor"), {{QStringLiteral("duration"), 123}}));
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 777}}));
        loader.rescanNow();

        // Leg 1 — scoped discard (the per-page kebab Discard). The leaf file
        // did not exist before this session, so reverting removes it.
        QVERIFY(c.revertPendingUnder(QStringList{QStringLiteral("editor.snapIn")}));
        QVERIFY(!c.hasOverride(QStringLiteral("editor.snapIn")));
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toInt(), 123);

        // Leg 2 — bulk clear (the page Reset buttons), which deletes every
        // in-scope file and refreshes once for the batch.
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 888}}));
        loader.rescanNow();
        QCOMPARE(c.clearOverridesUnder(QStringList{QStringLiteral("editor.snapIn")}), 1);
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toInt(), 123);

        // Leg 3 — synchronous global discard, which takes the parent with it,
        // so the leaf falls all the way through to the library default.
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 999}}));
        loader.rescanNow();
        QVERIFY(c.revertPending());
        QVERIFY(!c.hasOverride(QStringLiteral("editor")));
        QVERIFY(!c.hasOverride(QStringLiteral("editor.snapIn")));
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toDouble(),
                 PhosphorAnimation::Profile::DefaultDuration);

        // Leg 4 — the ASYNC discard, which is what StagingDomain::discard()
        // dispatches and therefore the path the UI actually takes. It restores
        // off the GUI thread, so its refresh lives in the finished handler and
        // is a separate call site from leg 3's.
        QVERIFY(c.setOverride(QStringLiteral("editor"), {{QStringLiteral("duration"), 456}}));
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), {{QStringLiteral("duration"), 654}}));
        loader.rescanNow();
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toInt(), 654);

        QSignalSpy done(&c, &AnimationsPageController::discardResult);
        c.asyncRevertPending();
        // QTRY, not spy.wait(): asyncRevertPending emits discardResult
        // SYNCHRONOUSLY on two early-return branches (a worker already in
        // flight, or nothing pending), and wait() ignores an emission already
        // recorded before it was called. If either branch were ever taken,
        // wait() would block the full timeout and then fail for the wrong
        // reason.
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 5000);
        QVERIFY(!c.hasOverride(QStringLiteral("editor")));
        QVERIFY(!c.hasOverride(QStringLiteral("editor.snapIn")));
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toDouble(),
                 PhosphorAnimation::Profile::DefaultDuration);
    }

    /// The registry is still the source for every level this controller does
    /// NOT write, which in the settings app means bundled and system-dir
    /// profiles. Dropping it in favour of the disk read would have silenced
    /// them.
    void resolvedProfile_stillReadsTheRegistryWhereNoUserFileExists()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        PhosphorAnimation::PhosphorProfileRegistry registry;
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(&registry);
        const auto unpublish = qScopeGuard([]() {
            PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        });

        PhosphorAnimation::Profile bundled;
        bundled.duration = 456;
        registry.registerProfile(QStringLiteral("editor"), bundled);

        // No user file anywhere on the chain: the parent's registry entry
        // reaches the leaf.
        QCOMPARE(c.resolvedProfile(QStringLiteral("editor.snapIn")).value(QStringLiteral("duration")).toInt(), 456);
    }

    // ─── Path traversal hardening (security) ──────────────────────────────

    /// `setOverride` MUST reject any path that isn't a built-in event
    /// path. A crafted `"../etc/passwd"` would otherwise let a hostile
    /// QML caller write outside `userProfilesDir()`.
    void setOverride_rejectsTraversalPaths()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QSignalSpy spy(&c, &AnimationsPageController::overrideChanged);

        QVERIFY(!c.setOverride(QStringLiteral("../etc/passwd"), {{QStringLiteral("duration"), 100}}));
        QVERIFY(!c.setOverride(QStringLiteral("../../bad"), {{QStringLiteral("duration"), 100}}));
        QVERIFY(!c.setOverride(QStringLiteral("..\\windows-path"), {{QStringLiteral("duration"), 100}}));
        QVERIFY(!c.setOverride(QStringLiteral("editor/../../etc"), {{QStringLiteral("duration"), 100}}));
        // Plausible-looking but unknown paths are also rejected
        // (membership in allBuiltInPaths is the gate, not just lexical
        // shape).
        QVERIFY(!c.setOverride(QStringLiteral("not.a.real.path"), {{QStringLiteral("duration"), 100}}));

        QCOMPARE(spy.count(), 0);

        // No file landed anywhere under the tmp dir.
        QDir scan(tmp.path());
        const auto entries = scan.entryList(QDir::Files | QDir::NoDotAndDotDot);
        QVERIFY2(entries.isEmpty(),
                 qPrintable(QStringLiteral("traversal write leaked: ") + entries.join(QLatin1Char(','))));
    }

    /// `clearOverride` and `hasOverride` MUST also reject non-event paths
    /// — they share the same path → file-path mapping as setOverride.
    void clearAndHasOverride_rejectTraversalPaths()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        QVERIFY(!c.hasOverride(QStringLiteral("../etc/passwd")));
        QVERIFY(!c.clearOverride(QStringLiteral("../etc/passwd")));
        QVERIFY(!c.hasOverride(QStringLiteral("not.a.real.path")));
        QVERIFY(!c.clearOverride(QStringLiteral("not.a.real.path")));
    }

    // ─── Pass-1 behaviour pins ────────────────────────────────────────────

    /// `setOverride` compare-and-skip: writing the same Profile twice
    /// must not fire a second `overrideChanged` / `pendingChangesChanged`.
    /// Pre-fix the second write rewrote an identical file and lit Save.
    void setOverride_repeatedWriteIsNoOp()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AnimationsPageController c;
        c.setUserProfilesDirOverride(tmp.path());

        const auto profile = QVariantMap{{QStringLiteral("duration"), 250},
                                         {QStringLiteral("curve"), QStringLiteral("0.33,1.00,0.68,1.00")}};

        QSignalSpy overrideSpy(&c, &AnimationsPageController::overrideChanged);
        QSignalSpy pendingSpy(&c, &AnimationsPageController::pendingChangesChanged);

        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), profile));
        QCOMPARE(overrideSpy.count(), 1);
        QCOMPARE(pendingSpy.count(), 1);

        // Second identical write — must short-circuit, no extra signals.
        QVERIFY(c.setOverride(QStringLiteral("editor.snapIn"), profile));
        QCOMPARE(overrideSpy.count(), 1);
        QCOMPARE(pendingSpy.count(), 1);
    }

    // ─── Shader-leg support gate ──────────────────────────────────────────

    /// Pin the shader-leg-support predicate against the call sites that
    /// actually consume a leg. `supportsShaderLeg` is the predicate the QML
    /// shader-picker visibility is bound to; if the surface set in
    /// `src/core/types/animationshadersupportedpaths.h` drifts away from those call
    /// sites, the QML would either expose pickers that do nothing (drift in one
    /// direction) or hide pickers for events that DO produce shader legs (drift
    /// in the other). Per that header, consumption runs through three
    /// mechanisms, not just the daemon's: `resolveShaderEffect` from
    /// `OverlayService::buildOsdConfig` / `buildLayoutPickerConfig` /
    /// `buildZoneSelectorConfig` / `buildSnapAssistConfig` (osd + popup
    /// families), `tryBeginShaderForEvent` under
    /// `kwin-effect/plasmazoneseffect/` (window_lifecycle for
    /// open/close/move/maximize/focus, daemon_apply for minimize), and
    /// `resolveShaderWithDefault`, driving both DesktopTransitionManager from
    /// `kwin-effect/plasmazoneseffect/lifecycle.cpp` (the screen-level desktop
    /// switch and peek legs) and the snap geometry legs through
    /// `applyWindowGeometry` in `kwin-effect/plasmazoneseffect/drag_snap.cpp`.
    void supportsShaderLeg_matchesConsumedLegCallSites()
    {
        AnimationsPageController c;

        // Collected, not asserted one at a time. A taxonomy change can flip
        // several paths at once, and a bare QVERIFY aborts the whole slot on
        // the first, so the rest surface one rebuild apart. Same
        // collect-then-assert-once shape the other broad checks in this file
        // use.
        QStringList wrong;
        const auto expect = [&c, &wrong](const QString& path, bool supported) {
            if (c.supportsShaderLeg(path) == supported)
                return;
            wrong.append(QStringLiteral("%1 (expected %2)")
                             .arg(path.isEmpty() ? QStringLiteral("<empty>") : path,
                                  supported ? QStringLiteral("supported") : QStringLiteral("unsupported")));
        };

        // Genuine OSDs (consumed leaves).
        expect(QStringLiteral("osd.show"), true);
        expect(QStringLiteral("osd.hide"), true);

        // Popup family — leg-leaf paths (consumed leaves).
        expect(QStringLiteral("popup.layoutPicker.show"), true);
        expect(QStringLiteral("popup.layoutPicker.hide"), true);
        expect(QStringLiteral("popup.zoneSelector.show"), true);
        expect(QStringLiteral("popup.zoneSelector.hide"), true);
        expect(QStringLiteral("popup.snapAssist.show"), true);
        expect(QStringLiteral("popup.snapAssist.hide"), true);
        // The cheatsheet family, consumed by buildCheatsheetConfig. Added
        // after this slot was found to have drifted from its source of truth:
        // because the list below is a hand-maintained allowlist, an ADDED
        // supported path is structurally invisible to it, and the cheatsheet
        // leaves are the proof that happens.
        expect(QStringLiteral("popup.cheatsheet.show"), true);
        expect(QStringLiteral("popup.cheatsheet.hide"), true);

        // Window family — consumed leaves driven by the KWin effect under
        // kwin-effect/plasmazoneseffect/. The lifecycle legs go through
        // tryBeginShaderForEvent (window_lifecycle for windowAdded,
        // windowClosed, windowStartUserMovedResized for the held move,
        // windowMaximizedStateChanged and windowActivated; daemon_apply for
        // minimizedChanged), while the snap geometry legs resolve through
        // applyWindowGeometry in drag_snap.cpp. Both run the resolved shader
        // on the OffscreenEffect's redirected texture quad.
        expect(QStringLiteral("window.appearance.open"), true);
        expect(QStringLiteral("window.appearance.close"), true);
        expect(QStringLiteral("window.appearance.minimize"), true);
        expect(QStringLiteral("window.movement.maximize"), true);
        expect(QStringLiteral("window.movement.move"), true);
        expect(QStringLiteral("window.movement.snapIn"), true);
        expect(QStringLiteral("window.movement.snapOut"), true);
        expect(QStringLiteral("window.movement.layoutSwitch"), true);
        expect(QStringLiteral("window.appearance.focus"), true);
        // The resize legs were dropped from the taxonomy: the interactive
        // edge-drag has no discrete before/after for a shader to play, and
        // snapResize never had a callsite. Stale config overrides on these
        // paths must prune, so they stay unsupported.
        expect(QStringLiteral("window.movement.resize"), false);
        expect(QStringLiteral("window.movement.snapResize"), false);
        // Desktop family — the two-texture switch and the show-desktop peek
        // are consumed leaves too (the KWin effect's DesktopTransitionManager
        // resolves them in the desktopChanged / showingDesktopChanged handlers,
        // not per-window tryBeginShaderForEvent legs).
        expect(QStringLiteral("desktop.switch"), true);
        expect(QStringLiteral("desktop.peek"), true);
        // The "All Desktop Events" parent row is the desktop family root, and
        // an ancestor of the consumed switch and peek leaves. It is
        // shader-pickable too (its picker binds to this), and a pack set there
        // cascades to both legs — so it is supported for the same reason the
        // popup/osd parents below are, not merely as an ancestor of a consumed
        // leaf.
        expect(QStringLiteral("desktop"), true);

        // Ancestors of consumed leaves — supported because the
        // resolver walks them on the way to the leaf, so a
        // shader override here cascades to every descendant. Without
        // this, the user would have to set the same shader on every
        // popup leaf individually instead of once at the parent.
        expect(QStringLiteral("global"), true);
        expect(QStringLiteral("osd"), true);
        expect(QStringLiteral("popup"), true);
        expect(QStringLiteral("popup.layoutPicker"), true);
        expect(QStringLiteral("popup.zoneSelector"), true);
        expect(QStringLiteral("popup.snapAssist"), true);
        expect(QStringLiteral("popup.cheatsheet"), true);
        // `panel` is no longer a popup ancestor — popups moved to their
        // own root, leaving `panel` with only slideIn/slideOut/fadeIn/
        // fadeOut which the daemon's overlay service never consumes.
        expect(QStringLiteral("panel"), false);
        // `window` itself is now a consumable ancestor — setting a
        // shader at the family root cascades to every leaf above.
        expect(QStringLiteral("window"), true);
        // The intermediate cascade parents the parent-card UX relies on.
        expect(QStringLiteral("window.movement"), true);
        expect(QStringLiteral("window.appearance"), true);

        // Paths the resolver never walks through — any assignment would
        // be runtime-dead and silently shadow what the user thought
        // they set on a sibling. Must stay unsupported.
        expect(QStringLiteral("editor"), false);
        expect(QStringLiteral("editor.snapIn"), false);
        expect(QStringLiteral("widget"), false);
        expect(QStringLiteral("widget.fadeIn"), false);
        expect(QStringLiteral("workspace"), false);
        expect(QStringLiteral("workspace.switchIn"), false);
        expect(QStringLiteral("cursor"), false);
        // Sibling paths under `panel` and `osd` that aren't ancestors
        // of any consumed leaf.
        expect(QStringLiteral("panel.slideIn"), false);
        expect(QStringLiteral("panel.slideOut"), false);
        expect(QStringLiteral("osd.pop"), false);
        expect(QStringLiteral("osd.dim"), false);
        expect(QStringLiteral("popup.layoutPicker.popIn"), false);
        // Empty path / nonsense path.
        expect(QString(), false);
        expect(QStringLiteral("../etc/passwd"), false);

        QVERIFY2(wrong.isEmpty(),
                 qPrintable(QStringLiteral("supportsShaderLeg disagrees with the consumed-leg call sites for: %1")
                                .arg(wrong.join(QStringLiteral(", ")))));
    }
};

QTEST_MAIN(TestAnimationsPageController)
#include "test_animations_page_controller.moc"
