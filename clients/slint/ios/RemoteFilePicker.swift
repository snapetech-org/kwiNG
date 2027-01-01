// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
import Foundation
import UIKit
import UniformTypeIdentifiers

@_silgen_name("kwing_slint_remote_upload_selected")
private func deliverRemoteUpload(_ path: UnsafePointer<CChar>?)

@_silgen_name("kwing_slint_remote_download_export_finished")
private func deliverRemoteExportFinished()

@_silgen_name("kwing_slint_remote_download_export_failed")
private func deliverRemoteExportFailed(_ error: UnsafePointer<CChar>?)

private final class RemoteFilePickerDelegate: NSObject, UIDocumentPickerDelegate {
    private enum Operation {
        case upload
        case download(URL)
    }

    static let shared = RemoteFilePickerDelegate()
    private var operation: Operation?
    private let maximumUploadBytes = 64 * 1024 * 1024

    func presentUploadPicker() {
        present(UIDocumentPickerViewController(forOpeningContentTypes: [.item], asCopy: true), operation: .upload)
    }

    func presentDownloadPicker(path: URL) {
        let picker = UIDocumentPickerViewController(forExporting: [path], asCopy: true)
        present(picker, operation: .download(path))
    }

    func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
        guard let operation else { return }
        self.operation = nil
        switch operation {
        case .upload:
            guard let source = urls.first else {
                deliverRemoteUpload(nil)
                return
            }
            do {
                let path = try stageUpload(from: source)
                path.withCString { deliverRemoteUpload($0) }
            } catch {
                deliverRemoteUpload(nil)
            }
        case .download:
            guard !urls.isEmpty else {
                reportExportFailure("No export destination was selected.")
                return
            }
            deliverRemoteExportFinished()
        }
    }

    func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
        guard let operation else { return }
        self.operation = nil
        switch operation {
        case .upload:
            deliverRemoteUpload(nil)
        case .download:
            reportExportFailure("The file export was cancelled.")
        }
    }

    private func present(_ picker: UIDocumentPickerViewController, operation: Operation) {
        DispatchQueue.main.async {
            guard let scene = UIApplication.shared.connectedScenes
                .compactMap({ $0 as? UIWindowScene }).first,
                  let root = scene.windows.first(where: \.isKeyWindow)?.rootViewController else {
                switch operation {
                case .upload:
                    deliverRemoteUpload(nil)
                case .download:
                    self.reportExportFailure("The file picker is unavailable.")
                }
                return
            }
            var presenter = root
            while let presented = presenter.presentedViewController { presenter = presented }
            self.operation = operation
            picker.delegate = self
            presenter.present(picker, animated: true)
        }
    }

    private func stageUpload(from source: URL) throws -> URL {
        let hasScopedAccess = source.startAccessingSecurityScopedResource()
        defer {
            if hasScopedAccess { source.stopAccessingSecurityScopedResource() }
        }
        let name = source.lastPathComponent
        guard !name.isEmpty, name != ".", name != "..", !name.contains("/"), !name.contains("\\") else {
            throw CocoaError(.fileReadInvalidFileName)
        }
        let directory = FileManager.default.temporaryDirectory
            .appendingPathComponent("kwing-remote-upload-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false)
        let destination = directory.appendingPathComponent(name, isDirectory: false)
        do {
            let input = try FileHandle(forReadingFrom: source)
            defer { try? input.close() }
            guard FileManager.default.createFile(atPath: destination.path, contents: nil) else {
                throw CocoaError(.fileWriteUnknown)
            }
            let output = try FileHandle(forWritingTo: destination)
            defer { try? output.close() }
            var total = 0
            while let chunk = try input.read(upToCount: 64 * 1024), !chunk.isEmpty {
                total += chunk.count
                guard total <= maximumUploadBytes else {
                    throw CocoaError(.fileReadTooLarge)
                }
                try output.write(contentsOf: chunk)
            }
            return destination
        } catch {
            try? FileManager.default.removeItem(at: directory)
            throw error
        }
    }

    private func reportExportFailure(_ message: String) {
        message.withCString { deliverRemoteExportFailed($0) }
    }
}

@_cdecl("kwing_pick_remote_upload_file")
public func pickRemoteUploadFile() {
    RemoteFilePickerDelegate.shared.presentUploadPicker()
}

@_cdecl("kwing_export_remote_download")
public func exportRemoteDownload(_ path: UnsafePointer<CChar>) {
    let path = String(cString: path)
    RemoteFilePickerDelegate.shared.presentDownloadPicker(path: URL(fileURLWithPath: path))
}
