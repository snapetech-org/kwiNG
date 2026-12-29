// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
import Foundation
import UIKit
import UniformTypeIdentifiers

@_silgen_name("kwing_slint_run")
private func runKwingSlint()

@_silgen_name("kwing_slint_private_key_selected")
private func deliverPrivateKey(_ bytes: UnsafePointer<UInt8>?, _ length: Int)

@main
private struct KwingApp {
    static func main() {
        runKwingSlint()
    }
}

private final class PrivateKeyPickerDelegate: NSObject, UIDocumentPickerDelegate {
    static let shared = PrivateKeyPickerDelegate()

    func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
        guard let url = urls.first else { return }
        let hasScopedAccess = url.startAccessingSecurityScopedResource()
        defer {
            if hasScopedAccess { url.stopAccessingSecurityScopedResource() }
        }
        do {
            let file = try FileHandle(forReadingFrom: url)
            defer { try? file.close() }
            var data = try file.read(upToCount: 128 * 1024 + 1) ?? Data()
            defer { data.resetBytes(in: 0..<data.count) }
            guard !data.isEmpty, data.count <= 128 * 1024 else {
                deliverPrivateKey(nil, 0)
                return
            }
            data.withUnsafeBytes { buffer in
                deliverPrivateKey(buffer.bindMemory(to: UInt8.self).baseAddress, data.count)
            }
        } catch {
            deliverPrivateKey(nil, 0)
        }
    }
}

@_cdecl("kwing_pick_private_key")
public func pickPrivateKey() {
    DispatchQueue.main.async {
        guard let scene = UIApplication.shared.connectedScenes
            .compactMap({ $0 as? UIWindowScene }).first,
              let root = scene.windows.first(where: \.isKeyWindow)?.rootViewController else {
            return
        }
        var presenter = root
        while let presented = presenter.presentedViewController { presenter = presented }
        let picker = UIDocumentPickerViewController(forOpeningContentTypes: [.item], asCopy: true)
        picker.delegate = PrivateKeyPickerDelegate.shared
        presenter.present(picker, animated: true)
    }
}
