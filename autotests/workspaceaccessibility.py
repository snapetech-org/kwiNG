# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
"""Isolated Qt Quick workflow tests. Run with PySide6 6.11 and Quick Controls
Basic or Fusion. Use real delegates, key events, focus and accessible names.
Substitute only KDE presentation helpers and service data. Native application
tests exercise the actual providers, shortcuts, loaders and KDE integration.
"""

import os
import re
import tempfile
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_CONTROLS_STYLE", "Basic")
from PySide6.QtCore import QObject, Qt, QUrl, qInstallMessageHandler
from PySide6.QtGui import QAccessible, QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine
from PySide6.QtQuick import QQuickWindow
from PySide6.QtTest import QTest

app = QGuiApplication([])
QAccessible.setActive(True)
warnings = []
qInstallMessageHandler(lambda kind, context, message: warnings.append(message))
engine = QQmlApplicationEngine()
source = Path(__file__).resolve().parents[1] / "src" / "declarative"
temporary = tempfile.TemporaryDirectory()
f = Path(temporary.name)
(f / "WorkspaceList.qml").write_text((source / "WorkspaceList.qml").read_text())
guide = (source / "GuideFailure.qml").read_text().replace("import org.kde.ki18n", "")
(f / "GuideFailure.qml").write_text(re.sub(r'KI18n.i18nc\("[^"]*", *', "(", guide))
area = (
    (source / "WorkspaceTextArea.qml").read_text().replace("import org.kde.ki18n", "")
)
(f / "WorkspaceTextArea.qml").write_text(re.sub(r'KI18n.i18nc\("[^"]*", *', "(", area))
# Isolate the asynchronous editor without creating any network service.
remote = (source / "RemoteFilesDialog.qml").read_text()
start = remote.index("    Controls.Dialog {\n        id: editDialog")
end = remote.index("\n    contentItem: ColumnLayout {", start)
wrapper = """pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
Controls.Dialog {
    id: dialog
    width: 760
    height: 640
    objectName: "remoteFixture"
    property var selected: null
    property QtObject browser: QtObject {
        property string previewName: "data.txt"
        property string previewText: "original"
        property string endpoint: "sample"
        property string path: "/files"
        property string message: "Pending"
        property bool editing: false
        signal comparisonFinished(bool ok, string text, bool different, string detail)
        function compareText() { editing = true; return true }
        function cancelComparison() { editing = false }
        function loadComparison() { previewText = "changed"; return true }
        signal editFinished(bool saved, string detail)
        function saveText(...args) { editing = true; return true }
    }
    function compared(ok:bool) { browser.editing = false; browser.comparisonFinished(ok,"changed",true,ok ? "Changed" : "Unavailable") }
    function finish(ok:bool) { browser.editing = false; browser.editFinished(ok,"Save failed") }
    function begin() { editDialog.open() }
"""
wrapper += remote[remote.index("    readonly property bool dirty:"):remote.index("    function reviewClose()")]
wrapper += remote[start:end] + "\n}"
(f / "RemoteReview.qml").write_text(
    re.sub(
        r'KI18n.i18nc\("[^"]*", *',
        "(",
        wrapper.replace("Kirigami.Units.gridUnit", "18"),
    )
)
for name in [
    "GettingStartedDialog",
    "PaneHistorySearch",
    "GroupInputDialog",
    "WorkflowHelpDialog",
    "LocalFilesDialog",
    "DirectoryPager",
]:
    s = (source / (name + ".qml")).read_text()
    for t in [
        "import org.kde.ki18n",
        "import org.kde.kirigami as Kirigami",
        "import io.github.snapetech_org.kwing",
    ]:
        s = s.replace(t, "")
    for k, v in {
        "KI18n.i18nc(": "dialog.trc(",
        "KI18n.i18ncp(": "dialog.trp(",
        "Kirigami.Units.largeSpacing": "8",
        "Kirigami.Units.gridUnit": "18",
        "Kirigami.Units.smallSpacing": "4",
        "Kirigami.Units.iconSizes.smallMedium": "22",
        "Kirigami.Theme.negativeTextColor": '"red"',
        "required property TabModel sessionModel": "required property var sessionModel",
        "required property WindowManager windowManager": "property var windowManager: null",
        "TextFormatting.escapeBidiControls(": "String(",
        "Kirigami.Icon {": "Item { property string source;",
        "WorkspaceHistorySearch {": "FakeSearch {",
    }.items():
        s = s.replace(k, v)
    if name == "DirectoryPager":
        s = s.replace("pager.", "dialog.").replace("id: pager", "id: dialog")
    s = s.replace(
        "id: dialog",
        """id: dialog
    function trc(ctx, str, ...args) {return args.reduce((s,a,i)=>s.replace("%"+(i+1),String(a)),str)}
    function trp(ctx, a,b,n){return trc(ctx, n===1?a:b,n)}""",
        1,
    )
    (f / (name + ".qml")).write_text(s)
# Keep the real Find controls, field, keyboard handlers and debounce timer.
(f / "TerminalSearchField.qml").write_text((source / "TerminalSearchField.qml").read_text())
bar = (source / "TerminalSearchBar.qml").read_text()
bar = re.sub(r"import (?:org.kde|io.github).*", "", bar)
bar = re.sub(r"    Binding \{.*?\n    \}", "", bar, flags=re.S)
bar = re.sub(r"^ +(?:Kirigami\.|palette.base:).*", "", bar, flags=re.M)
bar = re.sub(r'KI18n.i18nc\("[^"]*", *', "(", bar)
bar = re.sub(r"Kirigami.Units.[a-zA-Z.]+", "12", bar)
(f / "TerminalSearchBar.qml").write_text(bar.replace("property TerminalView", "property QtObject"))
(f / "FakeSearch.qml").write_text("""import QtQuick
QtObject {
 property bool busy:false
 property bool started:false
 property var hits: []
 property int total:2
 property int completed:2
 property int excluded:0
 property int failed:0
 property int limited:0
 signal changed()
 function cancel(){hits=[];started=false}
 function startFiltered(...args){started=true;hits=[{window:"Sample",label:"First",id:"A",count:2},{window:"Test",label:"Second",id:"B",count:3}];return true}
 function preview(...args){return "Example"}
}""")
(f / "check.qml").write_text("""import QtQuick
import QtQuick.Controls
ApplicationWindow {
 width: 1050; height:700; visible: true
 TextField {objectName:"base";focus:true}
 QtObject {id: sample
  objectName: "sample"
  property int version: 1
  property bool inputBroadcastActive: false
  property var inputBroadcastRecipientIds: []
  property string inputBroadcastStatus: ""
  property int inputBroadcastRecipientLimit: 16
  property int currentIndex: 0
  property var groupCommandHistory: []
  property var durableGroupCommandHistory: []
  property var savedInputRecipientSets: []
  property var inputRecipientFixture: []
  function currentPaneId(){return "a"}
  function tabGroups(){return ["build", "run"]}
  function addGroupCommandToHistory(command,persistAcrossRestarts){groupCommandHistory=[command,...groupCommandHistory.filter(item=>item!==command)].slice(0,20);if(persistAcrossRestarts)durableGroupCommandHistory=[command,...durableGroupCommandHistory.filter(item=>item!==command)].slice(0,20);return true}
  function clearGroupCommandHistory(){groupCommandHistory=[];durableGroupCommandHistory=[];return true}
  function saveInputRecipientSet(name, recipientIds, persistAcrossRestarts){const existing=savedInputRecipientSets.findIndex(item=>item.name.toLowerCase()===name.trim().toLowerCase());if(existing<0&&savedInputRecipientSets.length>=20)return false;const targetKeys=inputRecipientFixture.filter(item=>recipientIds.includes(item.id)).map(item=>item.targetKey);if(targetKeys.length!==recipientIds.length)return false;const sets=savedInputRecipientSets.filter(item=>item.name.toLowerCase()!==name.trim().toLowerCase());savedInputRecipientSets=[{name:name.trim(),recipientIds:persistAcrossRestarts?[]:recipientIds.slice(),targetKeys,persistent:!!persistAcrossRestarts},...sets];return true}
  function importInputRecipientSet(name, targetKeys, persistAcrossRestarts){if(savedInputRecipientSets.length>=20||savedInputRecipientSets.some(item=>item.name.toLowerCase()===name.trim().toLowerCase())||!targetKeys.length)return false;savedInputRecipientSets=[{name:name.trim(),recipientIds:[],targetKeys:targetKeys.slice(),persistent:!!persistAcrossRestarts},...savedInputRecipientSets];return true}
  function exportInputRecipientSet(name, file){return savedInputRecipientSets.some(item=>item.name===name)&&file.toString().length>0}
  function previewInputRecipientSetImport(file){return file.toString().length>0?{valid:true,name:"Imported Targets",targetKeys:["slot-a"],targetSummaries:["Tab 1, pane 1 · local shell"]}:{valid:false}}
  function removeInputRecipientSet(name){const sets=savedInputRecipientSets.filter(item=>item.name.toLowerCase()!==name.toLowerCase());if(sets.length===savedInputRecipientSets.length)return false;savedInputRecipientSets=sets;return true}
  function startInputBroadcast(recipients, acknowledgeRemoteRisk){return acknowledgeRemoteRisk}
  function submitToPanes(recipients, command, acknowledgeRemoteRisk){return {accepted:recipients.length,failed:0,partial:0,error:""}}
  function pasteToPanes(recipients, text, acknowledgeRemoteRisk){return {accepted:recipients.length,failed:0,error:""}}
  function previewLocalFile(path){return {ok:true, text:version===1?"from disk":"external",revision:version,editable:true}}
  function saveLocalFile(...args){version++; return {ok:false, conflict:true, error:"File changed"}}
  function saveLocalCopy(source, name, text, crlf, bom){
    return name === "copy.txt" && text === "draft" ? {ok:true,path:"/copy.txt",revision:3} : {ok:false,error:"Already exists"}
  }
  function validDraft(t){return true}
  function localBrowserStart(){return "/"}
  signal localFilesReady(var page)
  function cancelLocalScan(){}
  function scanLocalFiles(path, hidden, filter, cursor, previous) {
    const rows=[{name:"hello",path:"/hello",directory:true},{name:"readme",size:52,path:"/readme",previewable:true}]
    localFilesReady({ok:true, path:path,parent:"/",entries:rows.filter(e=>e.name.includes(filter.toLowerCase())),before:0,after:0,total:2})
  }
  function inputRecipients(){return inputRecipientFixture.length?inputRecipientFixture:[{label:"Shell 1",context:"Host A",eligible:true,oneShotEligible:true,broadcastEligible:true,remote:false,broadcastContext:"Host A",tabIndex:0,activeInTab:true,visible:true,tabGroup:"build",id:"a"},{label:"Shell 2",context:"Host B",eligible:true,oneShotEligible:true,broadcastEligible:true,remote:false,broadcastContext:"Host B",tabIndex:1,activeInTab:true,visible:false,tabGroup:"build",id:"b"}]}
 }
 TerminalSearchBar {
  objectName: "inlineFind"
  width: parent.width
  visible: false
  terminal: QtObject {
   objectName: "findTarget"
   property bool searchBusy: false
   property int searchMatchCount: -1
   property string searchStatus: ""
   property string recording: ""
   signal sessionChanged()
   function findFiltered(...args) {recording = args.join("|")}
   function find(...args) {recording = args.join("|")}
   function clearSearch() {recording = ""}
  }
  onFiltersEdited: options => filters = options
 }
 GettingStartedDialog {parent:Overlay.overlay}
 RemoteReview {parent:Overlay.overlay}
 GroupInputDialog {parent:Overlay.overlay; sessionModel:sample}
 LocalFilesDialog {parent:Overlay.overlay; sessionModel:sample}
 PaneHistorySearch {parent:Overlay.overlay; sessionModel:sample; initialQuery:"ABC"}
 WorkflowHelpDialog {id: help;parent:Overlay.overlay}
 function demo(){help.topics=[{id:"quick",title:"Quick Terminal",action:sample,keywords:"console",details:"abc",available:true},{id:"private",title:"Private Workspace Pane",action:sample,keywords:"privacy",details:"def",available:true}]; help.open()}
}""")

# Exercise the actual confirmation logic, modal guard and focus-restoration
# code with replaceable pane identities. No PTY or destructible history here.
main = (source / "Main.qml").read_text()
loaders = main[
    main.index("    component PopupLoader:") : main.index("    component MenuButton:")
]
review = main[
    main.index("    function reviewPane(") : main.index(
        "    DialogLoader {\n        id: closeLoader"
    )
]
palette = main[
    main.index("    function rankPalette(") : main.index(
        "    function rememberPaletteAction("
    )
]
test_window = (f / "check.qml").read_text()
test_window = (
    "pragma ComponentBehavior: Bound\nimport QtQuick.Window\nimport QtQuick.Controls as Controls\nimport QtQuick.Templates as T\n"
    + test_window
)
test_window = test_window.replace(
    "ApplicationWindow {",
    """ApplicationWindow {
 id: root
 property var workflowHelpDialog: null
 property QtObject currentSession: exampleSession
 readonly property bool terminalActionsEnabled: !reviewLoader.showing
 property var recentPaletteActions: []
 property var appSettings: ({palettePins: []})
 property int writes: 0
 property bool privacy: exampleSession.privatePane
 function focusTerminal() { baseField.forceActiveFocus() }
 function switchPane() { currentSession = currentSession === exampleSession ? secondSession : exampleSession }
 function trc(ctx, str, value) { return str.replace("%1",String(value)) }
 function ranked(query: string): string {
    const entries = [
      {label:"Paste Selection",description:"Ctrl+Shift+Ins",keywords:"",shortcuts:["Ctrl+Shift+Ins"],available:true},
      {label:"Paste",description:"Ctrl+Shift+V / Shift+Ins",keywords:"",shortcuts:["Ctrl+Shift+V","Shift+Ins"],available:true}
    ]
    return rankPalette(entries,query)[0]?.label ?? ""
 }
 QtObject {
    id: exampleSession
    property bool privatePane: false
    property string title: "Uno"
    function clearScrollback(){root.writes++}
    function resetTerminal(){root.writes++}
 }
 QtObject {id: secondSession; property bool privatePane: false; property string title:"Dos"}
 """
    + loaders.replace("property TerminalSession", "property QtObject")
    + review.replace("KI18n.i18nc(", "root.trc(")
    .replace("Kirigami.Units.gridUnit", "18")
    .replace("TextFormatting.escapeBidiControls(", "String(")
    + palette,
)
test_window = test_window.replace(
    'TextField {objectName:"base"', 'TextField {id:baseField;objectName:"base"'
)
(f / "check.qml").write_text(test_window)
engine.load(QUrl.fromLocalFile(str(f / "check.qml")))
assert engine.rootObjects(), warnings
window = engine.rootObjects()[0]
assert isinstance(window, QQuickWindow)


def wait():
    QTest.qWait(45)


def find(name):
    obj = window.findChild(QObject, name)
    assert obj, (name, warnings)
    return obj


def props(obj, attr):
    obj = obj.property(attr)
    return obj.toVariant() if hasattr(obj, "toVariant") else obj


def items(obj):
    yield obj
    for child in obj.childItems():
        yield from items(child)


def key(code):
    QTest.keyClick(window, code)
    wait()


def current_name():
    target = window.activeFocusItem()
    reader = QAccessible.queryAccessibleInterface(target)
    return reader.text(QAccessible.Name) if reader else ""


def reach(name):
    for _ in range(30):
        if current_name() == name:
            return
        key(Qt.Key_Tab)
    raise AssertionError((name, current_name(), warnings))


def open_dialog(name):
    dlg = find(name)
    dlg.open()
    QTest.qWait(200)
    assert dlg.property("opened"), warnings
    return dlg


wait()
assert window.ranked("Shift+Ins") == "Paste"
assert window.ranked("Ctrl+Shift+Ins") == "Paste Selection"
for operation in ("privacy", "clear", "reset"):
    find("base").forceActiveFocus()
    window.reviewPane(operation)
    QTest.qWait(200)
    assert current_name() == "Cancel", (current_name(), warnings)
    assert not window.property("terminalActionsEnabled")
    window.switchPane()
    wait()
    assert not find("confirmPaneChange").isEnabled()
    key(Qt.Key_Escape)
    QTest.qWait(200)
    window.switchPane()
    assert not window.property("privacy") and window.property("writes") == 0
for state in (True, False):
    window.reviewPane("privacy")
    QTest.qWait(200)
    assert current_name() == "Cancel"
    key(Qt.Key_Tab)
    assert find("confirmPaneChange").hasActiveFocus(), current_name()
    key(Qt.Key_Space)
    QTest.qWait(200)
    assert window.property("privacy") == state
    assert find("base").hasActiveFocus()
for width in (480, 1050):
    window.setWidth(width)
    tour = open_dialog("gettingStartedDialog")
    for step in (1, 2):
        key(Qt.Key_Space)
        assert tour.property("currentStep") == step and tour.property("opened")
    assert current_name() == "Finish"
    key(Qt.Key_Space)
    QTest.qWait(200)
    assert not tour.property("visible")

window.demo()
QTest.qWait(200)
help_dialog = find("workflowHelpDialog")
for letter in (Qt.Key_P, Qt.Key_R, Qt.Key_I):
    key(letter)
assert props(help_dialog, "selectedTopic")["id"] == "private"
key(Qt.Key_Return)
assert current_name() == "Private Workspace Pane", current_name()
key(Qt.Key_Escape)
assert window.activeFocusItem().objectName() == "helpQuery"
key(Qt.Key_Z)
assert props(help_dialog, "selectedTopic") is None
help_dialog.close()
QTest.qWait(200)
help_dialog.setProperty("initialTopic", "private")
help_dialog.setProperty("referenceOnly", True)
window.demo()
QTest.qWait(200)
assert props(help_dialog, "selectedTopic")["id"] == "private"
assert not any(
    i.isVisible() and i.property("text") == "Open Tool"
    for i in items(window.contentItem())
)
help_dialog.close()
QTest.qWait(200)

group = open_dialog("groupInputDialog")
assert find("importInputRecipientSet").text == "Import…"
assert find("exportInputRecipientSet").text == "Export…"
assert find("importInputRecipientSetReview") is not None
assert find("importedRecipientSetTargetPreview") is not None
reach("Shell 1")
key(Qt.Key_Down)
assert current_name() == "Shell 2"
assert props(group, "selectedIds") == []
key(Qt.Key_Space)
assert props(group, "selectedIds") == ["b"]
key(Qt.Key_Home)
assert current_name() == "Shell 1" and props(group, "selectedIds") == ["b"]
group.refresh()
wait()
assert props(group, "selectedIds") == []
sample = find("sample")
recipient_fixture = [
    {"label": "Local", "context": "/tmp", "eligible": True, "oneShotEligible": True, "broadcastEligible": True,
     "tabIndex": 0, "activeInTab": True, "visible": True,
     "remote": False, "broadcastContext": "/tmp", "tabGroup": "build", "id": "a", "targetKey": "slot-a"},
    {"label": "Remote", "context": "", "eligible": False, "oneShotEligible": True, "broadcastEligible": True,
     "tabIndex": 0, "activeInTab": True, "visible": False,
     "remote": True, "broadcastContext": "alice@example.test:22 (SSH alias: build)", "tabGroup": "build", "id": "remote", "targetKey": "slot-remote"},
    {"label": "Other", "context": "/srv", "eligible": True, "oneShotEligible": True, "broadcastEligible": True,
     "tabIndex": 1, "activeInTab": True, "visible": False,
     "remote": False, "broadcastContext": "/srv", "tabGroup": "run", "id": "other", "targetKey": "slot-other"},
]
sample.setProperty(
    "inputRecipientFixture",
    recipient_fixture,
)
group.refresh()
group.selectAllEligibleRecipients()
wait()
assert props(group, "selectedIds") == ["a", "remote", "other"]
group.selectCurrentTabRecipients()
wait()
assert props(group, "selectedIds") == ["a", "remote"]
group.selectVisibleRecipients()
wait()
assert props(group, "selectedIds") == ["a"]
group.selectTabGroup("build")
wait()
assert props(group, "selectedIds") == ["a", "remote"]
assert props(group, "hasRemoteBroadcastRecipients")
assert not props(group, "validBroadcastSelection")
assert not props(group, "validOneShotSelection")
find("saveInputRecipientSet").click()
wait()
find("inputRecipientSetName").setProperty("text", "Build Targets")
assert not props(find("rememberRecipientSetAcrossRestarts"), "checked")
find("saveInputRecipientSetConfirm").click()
wait()
assert props(sample, "savedInputRecipientSets") == [{"name": "Build Targets", "recipientIds": ["a", "remote"], "targetKeys": ["slot-a", "slot-remote"], "persistent": False}]
assert group.loadRecipientSet("Build Targets")
assert props(group, "selectedIds") == ["a", "remote"]
assert not props(group, "remoteBroadcastAcknowledged")
find("saveInputRecipientSet").click()
wait()
find("inputRecipientSetName").setProperty("text", "Restart Targets")
assert not props(find("rememberRecipientSetAcrossRestarts"), "checked")
find("rememberRecipientSetAcrossRestarts").click()
find("saveInputRecipientSetConfirm").click()
wait()
assert props(sample, "savedInputRecipientSets")[0] == {"name": "Restart Targets", "recipientIds": [], "targetKeys": ["slot-a", "slot-remote"], "persistent": True}
assert group.loadRecipientSet("Restart Targets")
assert props(group, "selectedIds") == ["a", "remote"]
restored_recipient_fixture = [dict(record, id=record["id"] + "-restored") for record in recipient_fixture]
sample.setProperty("inputRecipientFixture", restored_recipient_fixture)
assert group.loadRecipientSet("Restart Targets")
assert props(group, "selectedIds") == ["a-restored", "remote-restored"]
sample.setProperty("inputRecipientFixture", recipient_fixture)
sample.setProperty("inputRecipientFixture", [recipient_fixture[0], recipient_fixture[2]])
assert not group.loadRecipientSet("Build Targets")
assert props(group, "selectedIds") == []
assert "changed or ambiguous identity" in props(group, "message")
ambiguous_recipient_fixture = recipient_fixture + [dict(recipient_fixture[0], id="a-duplicate")]
sample.setProperty("inputRecipientFixture", ambiguous_recipient_fixture)
assert not group.loadRecipientSet("Restart Targets")
assert props(group, "selectedIds") == []
assert "changed or ambiguous identity" in props(group, "message")
sample.setProperty("inputRecipientFixture", recipient_fixture)
assert group.loadRecipientSet("Build Targets")
assert props(group, "selectedIds") == ["a", "remote"]
ack = find("groupRemoteBroadcastAcknowledgement")
ack.forceActiveFocus()
key(Qt.Key_Space)
assert props(group, "remoteBroadcastAcknowledged")
assert props(group, "validBroadcastSelection")
assert props(group, "validOneShotSelection")
find("groupInputRecipientSetSelector").setProperty("currentIndex", 0)
find("forgetInputRecipientSet").click()
assert props(sample, "savedInputRecipientSets") == [{"name": "Build Targets", "recipientIds": ["a", "remote"], "targetKeys": ["slot-a", "slot-remote"], "persistent": False}]
find("groupInputRecipientSetSelector").setProperty("currentIndex", 0)
find("forgetInputRecipientSet").click()
assert props(sample, "savedInputRecipientSets") == []
assert group.importRecipientSet("Imported Targets", ["slot-a"], False)
assert not group.importRecipientSet("imported targets", ["slot-a"], False)
assert not group.importRecipientSet("Invalid Targets", [], False)
assert props(sample, "savedInputRecipientSets") == [{"name": "Imported Targets", "recipientIds": [], "targetKeys": ["slot-a"], "persistent": False}]
assert group.loadRecipientSet("Imported Targets")
assert props(group, "selectedIds") == ["a"]
find("groupInputRecipientSetSelector").setProperty("currentIndex", 0)
find("forgetInputRecipientSet").click()
assert props(sample, "savedInputRecipientSets") == []
group.refresh()
wait()
assert not props(group, "remoteBroadcastAcknowledged")
assert props(group, "selectedIds") == []
group.setProperty("selectedIds", ["a"])
find("groupInputText").setProperty("text", "printf 'UNREMEMBERED_GROUP_COMMAND'")
review = find("groupSubmitReview")
review.open()
wait()
assert not props(find("rememberGroupCommand"), "checked")
assert not props(find("rememberGroupCommandAcrossRestarts"), "checked")
find("groupSubmitConfirmButton").click()
wait()
assert props(sample, "groupCommandHistory") == []
assert props(sample, "durableGroupCommandHistory") == []
group.setProperty("selectedIds", ["a"])
find("groupInputText").setProperty("text", "printf 'REMEMBERED_GROUP_COMMAND'")
review.open()
wait()
find("rememberGroupCommand").click()
find("groupSubmitConfirmButton").click()
wait()
assert props(sample, "groupCommandHistory") == ["printf 'REMEMBERED_GROUP_COMMAND'"]
assert props(sample, "durableGroupCommandHistory") == []
review.close()
group.setProperty("selectedIds", ["a"])
find("groupInputText").setProperty("text", "printf 'PERSISTED_GROUP_COMMAND'")
review.open()
wait()
assert not props(find("rememberGroupCommand"), "checked")
assert not props(find("rememberGroupCommandAcrossRestarts"), "checked")
find("rememberGroupCommandAcrossRestarts").click()
find("groupSubmitConfirmButton").click()
wait()
assert props(sample, "groupCommandHistory") == ["printf 'PERSISTED_GROUP_COMMAND'", "printf 'REMEMBERED_GROUP_COMMAND'"]
assert props(sample, "durableGroupCommandHistory") == ["printf 'PERSISTED_GROUP_COMMAND'"]
group.setProperty("selectedIds", [])
find("groupInputText").setProperty("text", "")
assert props(find("groupCommandHistory"), "visible")
group.loadGroupCommand("printf 'REMEMBERED_GROUP_COMMAND'")
assert props(find("groupInputText"), "text") == "printf 'REMEMBERED_GROUP_COMMAND'"
find("clearGroupCommandHistory").forceActiveFocus()
key(Qt.Key_Space)
assert props(find("groupCommandHistory"), "visible") is False
sample.setProperty(
    "inputRecipientFixture",
    [
        {"label": f"Pane {i}", "context": "Local", "eligible": True, "oneShotEligible": True,
         "broadcastEligible": True, "remote": False, "tabIndex": 0, "activeInTab": True,
         "visible": True, "id": str(i)}
        for i in range(17)
    ],
)
group.refresh()
wait()
reach("Pane 0")
for i in range(16):
    key(Qt.Key_Space)
    key(Qt.Key_Down)
assert len(props(group, "selectedIds")) == 16
key(Qt.Key_Space)
assert len(props(group, "selectedIds")) == 16
key(Qt.Key_Home)
key(Qt.Key_Space)
assert len(props(group, "selectedIds")) == 15
key(Qt.Key_End)
assert current_name() == "Pane 16"
group.close()
QTest.qWait(200)

local = open_dialog("localFilesDialog")
reach("hello")
key(Qt.Key_End)
assert current_name() == "readme"
assert props(local, "selected") is None
key(Qt.Key_Return)
assert props(local, "preview")["text"] == "from disk"
reach("Edit")
key(Qt.Key_Space)
assert current_name() == "Local text file contents"
key(Qt.Key_A)
assert local.property("dirty")
reach("Discard Edits")
key(Qt.Key_Space)
QTest.qWait(200)
assert local.property("dirty") and current_name() == "Keep Editing"
key(Qt.Key_Escape)
QTest.qWait(200)
assert local.property("dirty") and current_name() == "Local text file contents"
key(Qt.Key_Escape)
QTest.qWait(200)
assert current_name() == "Keep Editing"
reach("Discard Edits")
key(Qt.Key_Space)
QTest.qWait(200)
assert not local.property("dirty") and current_name() == "readme", (
    current_name(),
    warnings,
)
reach("Edit")
key(Qt.Key_Space)
file_editor = find("localFileEditor")
file_editor.setProperty("text", "draft")
reach("Save Changes")
key(Qt.Key_Space)
assert local.property("confirmingSave")
key(Qt.Key_Space)
QTest.qWait(200)
versions = find("localVersionReview")
assert versions.property("opened") and current_name() == "Keep Editing", (current_name(), warnings)
assert find("comparisonSource").property("text") == "external"
assert find("comparisonDraft").property("text") == "draft"
key(Qt.Key_Escape)
QTest.qWait(200)
assert local.property("dirty") and file_editor.property("text") == "draft"
reach("Compare / Save a Copy…")
key(Qt.Key_Space)
QTest.qWait(200)
reach("Reload from Disk")
key(Qt.Key_Space)
assert versions.property("reloadPending") and local.property("dirty")
key(Qt.Key_Escape)
QTest.qWait(200)
assert file_editor.property("text") == "draft"
reach("Compare / Save a Copy…")
key(Qt.Key_Space)
QTest.qWait(200)
reach("Save a Copy")
key(Qt.Key_Space)
assert versions.property("feedback") == "Already exists" and local.property("dirty")
find("localCopyName").setProperty("text","copy.txt")
key(Qt.Key_Space)
QTest.qWait(200)
assert not versions.property("visible") and not local.property("dirty")
assert props(local, "selected")["path"] == "/copy.txt"
assert file_editor.property("text") == "draft"
reach("Filter entire folder")
key(Qt.Key_H)
assert props(local, "selected") is None
local.close()
QTest.qWait(200)

history = open_dialog("paneHistorySearch")
assert len(props(history, "matches")) == 2
history.cancelSearch()
wait()
assert not props(history, "matches")
history.close()
QTest.qWait(200)

remote = open_dialog("remoteFixture")
remote.begin()
QTest.qWait(200)
editor = find("remoteTextDraft")
review = find("remoteTextReview")
editor.setProperty("text", "unsaved")
assert remote.property("dirty")
key(Qt.Key_Escape)
assert review.property("discarding") and current_name() == "Confirm discard"
key(Qt.Key_Escape)
assert not review.property("discarding") and editor.property("text") == "unsaved"
reach("Discard draft")
key(Qt.Key_Space)
assert review.property("discarding") and review.property("visible")
editor.setProperty("text", "unsaved2")
assert not review.property("discarding")
editor.setProperty("text", "unsaved")
editor.forceActiveFocus()
editor.setProperty("cursorPosition", 7)
QTest.keyClick(window, Qt.Key_Tab, Qt.ControlModifier)
wait()
assert editor.property("text") == "unsaved\t"
editor.setProperty("text", "unsaved")
for index, result in enumerate((None, False, True, True)):
    reach("Compare versions")
    key(Qt.Key_Space)
    assert review.property("comparing")
    if result is None:
        key(Qt.Key_Escape)
    else:
        remote.compared(result)
        wait()
    assert not review.property("comparing")
    assert editor.property("text") == "unsaved"
    if not result:
        assert not review.property("hasSnapshot")
        continue
    assert find("remoteSnapshot").property("text") == "changed"
    reach("Load snapshot")
    key(Qt.Key_Space)
    assert review.property("confirmLoad") and editor.property("text") == "unsaved"
    if index == 2:
        key(Qt.Key_Escape)
        assert not review.property("hasSnapshot") and editor.property("text") == "unsaved"
    else:
        key(Qt.Key_Space)
        assert not review.property("hasSnapshot") and editor.property("text") == "changed"
        assert not remote.property("dirty")
        editor.setProperty("text", "unsaved")
for success in (False, True):
    reach("I reviewed the draft and destination")
    key(Qt.Key_Space)
    save = find("saveRemoteDraft")
    assert save.isEnabled()
    assert editor.property("text") == "unsaved"
    reach(save.property("text"))
    key(Qt.Key_Space)
    wait()
    assert review.property("saving") and review.property("visible")
    assert editor.property("readOnly") and not save.isEnabled()
    remote.finish(success)
    QTest.qWait(200)
    assert review.property("visible") != success
    assert editor.property("text") == ("" if success else "unsaved")
    if not success:
        assert editor.hasActiveFocus() and not save.isEnabled()

bar = find("inlineFind")
bar.setProperty("visible", True)
bar.focusSearch()
key(Qt.Key_A)
QTest.qWait(160)
assert find("findTarget").property("recording") == "a|true"
for option in ["findMatchCase", "findWholeWord", "findRegex", "findLatestCommand"]:
    find("findFilters").click()
    wait()
    find(option).click()
    wait()
    assert find(option).property("checked")
QTest.qWait(180)
assert find("findTarget").property("recording") == "a|true|true|true|true|true"
QTest.keyClick(window, Qt.Key_Return, Qt.ShiftModifier)
wait()
assert find("findTarget").property("recording") == "a|false|true|true|true|true"
bar.setProperty("visible", False)

assert not warnings, warnings
print(
    "PASS",
    os.environ["QT_QUICK_CONTROLS_STYLE"],
    "confirmation, shortcuts, tour, help, recipients, files, history, remote failure and retry",
)
