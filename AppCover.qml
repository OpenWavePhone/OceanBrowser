import QtQml
import OpenWave.Cover 1.0

ApplicationCover {
    id: cover

    required property var app
    required property var store
    readonly property var view: !app.activePrivate && app.webView && !app.webView.privateBrowsing ? app.webView : null
    readonly property string address: view ? String(view.url) : ""
    readonly property bool web: app.pageMode === "web" && /^https?:/i.test(address)
    readonly property var tab: web ? app.tabs[app.activeTab] || null : null
    property string capture: ""
    property string captureTab: ""
    property string captureAddress: ""

    function restore() {
        if (!tab || (captureTab === tab.id && captureAddress === address))
            return
        capture = captureTab === tab.id ? "" : tab.preview
        captureTab = tab.id
        captureAddress = address
        delay.restart()
    }
    function take() {
        if (tab && tab.view === view && !app.errorVisible && !app.overviewOpen && view.visible)
            store.capturePreview(view, tab.id, false)
    }

    window: app
    style: web ? ApplicationCover.Page : ApplicationCover.Tinted
    headline: web ? String(view.title) : ""
    detail: web ? address.replace(/^https?:\/\//i, "").split(/[\/?#]/)[0].split("@").pop() : ""
    picture: tab && captureTab === tab.id ? capture : ""
    onTabChanged: Qt.callLater(cover.restore)
    onAddressChanged: Qt.callLater(cover.restore)
    onHeadlineChanged: if (web) delay.restart()
    onRefreshRequested: take()
    Component.onCompleted: restore()

    Timer {
        id: delay
        interval: 1500
        onTriggered: cover.take()
    }
    Connections {
        target: cover.store
        function onPreviewReady(id, source) {
            if (cover.tab && cover.tab.id === id && String(source).length)
                cover.capture = source
        }
    }
}
