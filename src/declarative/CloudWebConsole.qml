// SPDX-License-Identifier: GPL-3.0-only
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtWebEngine
import org.kde.ki18n
import io.github.snapetech_org.kwing

// Optional build only. Actual provider content; no custom login, bridge,
// user-agent spoofing, cookie transfer, credential access or script injection.
ColumnLayout {
    id: root
    required property ProjectTools providerTools
    required property string providerId
    property string status: ""
    // Offline qualification may instantiate the blank viewer without contacting a provider.
    property bool connectToProvider: true
    Controls.Label {
        Layout.fillWidth:true; wrapMode:Text.WordWrap
        text:KI18n.i18nc("@info","Isolated browser session. Provider sign-in and permissions are handled by the provider. External identity redirects, pop-ups, local files and certificate exceptions are blocked. If sign-in requires your normal browser, use Open in system browser.")
    }
    RowLayout {
        Layout.fillWidth:true
        Controls.Button { text:KI18n.i18nc("@action:button","Back"); enabled:web.canGoBack; onClicked:web.goBack() }
        Controls.Button { text:KI18n.i18nc("@action:button","Reload"); onClicked:{root.status="";web.reload()} }
        Controls.Label {
            Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText; font.bold:true
            text:root.providerTools.cloudWebOrigin(root.providerId,web.url)
            Accessible.name:KI18n.i18nc("@info:accessibility","Official provider web origin, %1", text)
        }
        Controls.Button { text:KI18n.i18nc("@action:button","Open in system browser"); onClicked:root.providerTools.openCloudWeb(root.providerId,true) }
    }
    Controls.ProgressBar { Accessible.name: KI18n.i18nc("@info", "Loading cloud console"); Layout.fillWidth:true; from:0; to:100; value:web.loadProgress; visible:web.loading }
    Controls.Label {
        Accessible.role: Accessible.StatusBar
        Accessible.name: text
        onTextChanged: if (this.text.length) Accessible.announce(this.text, Accessible.Polite)
        Layout.fillWidth:true; visible:root.status.length>0; text:root.status; wrapMode:Text.WordWrap; textFormat:Text.PlainText }
    WebEngineProfile {
        id: isolated
        offTheRecord:true
        httpCacheType:WebEngineProfile.MemoryHttpCache
        persistentCookiesPolicy:WebEngineProfile.NoPersistentCookies
        onDownloadRequested: function(download) {
            download.cancel()
            root.status=KI18n.i18nc("@info","Downloads are disabled in the embedded console. Use your system browser.")
        }
    }
    WebEngineView {
        id:web
        objectName:"embeddedProviderWebView"
        Layout.fillWidth:true; Layout.fillHeight:true
        profile:isolated
        url:root.connectToProvider?root.providerTools.cloudWebUrl(root.providerId):"about:blank"
        settings.javascriptCanAccessClipboard:false
        settings.javascriptCanPaste:false
        settings.javascriptCanOpenWindows:false
        settings.localContentCanAccessFileUrls:false
        settings.localContentCanAccessRemoteUrls:false
        settings.allowRunningInsecureContent:false
        settings.screenCaptureEnabled:false
        settings.pluginsEnabled:false
        settings.unknownUrlSchemePolicy:WebEngineSettings.DisallowUnknownUrlSchemes
        settings.fullScreenSupportEnabled:false
        onNavigationRequested: function(request) {
            if(!(root.connectToProvider?root.providerTools.cloudWebNavigationAllowed(root.providerId,request.url,request.isMainFrame):request.url.toString()==="about:blank")){
                request.action=WebEngineNavigationRequest.IgnoreRequest
                root.status=KI18n.i18nc("@info","A navigation outside the approved provider origins was blocked. Use your system browser for federated sign-in or other sites.")
            }
        }
        onNewWindowRequested: function(request) {
            // Do not call openIn(): unmanaged popups are intentionally blocked.
            root.status=KI18n.i18nc("@info","The provider requested another browser window. Use your system browser for this operation.")
        }
        onCertificateError: function(error) {
            error.rejectCertificate()
            root.status=KI18n.i18nc("@info","Certificate validation failed. The embedded console did not bypass it.")
        }
        onPermissionRequested: function(permission) { permission.deny() }
        onFileDialogRequested: function(request) {
            request.accepted=true
            request.dialogReject()
            root.status=KI18n.i18nc("@info","Local file selection is disabled. Use your system browser for uploads.")
        }
        onAuthenticationDialogRequested: function(request) {
            request.accepted=true
            request.dialogReject()
            root.status=KI18n.i18nc("@info","Browser authentication prompts are disabled. Use the provider's normal sign-in in your system browser.")
        }
        onFullScreenRequested: function(request) { request.reject() }
        onContextMenuRequested: function(request) { request.accepted=true }
        onLoadingChanged: function(info) {
            if(info.status===WebEngineView.LoadFailedStatus&&root.status.length===0)
                root.status=KI18n.i18nc("@info","The provider console could not load. Retry or open it in your system browser.")
        }
    }
}
