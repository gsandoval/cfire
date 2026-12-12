import Foundation

#if os(iOS)
import UIKit

private func cfireTopViewController() -> UIViewController? {
    let scenes = UIApplication.shared.connectedScenes
        .compactMap { $0 as? UIWindowScene }
    let activeScene = scenes.first(where: { $0.activationState == .foregroundActive }) ?? scenes.first
    guard let scene = activeScene else { return nil }
    let window = scene.windows.first(where: { $0.isKeyWindow }) ?? scene.windows.first
    guard var top = window?.rootViewController else { return nil }
    while let presented = top.presentedViewController {
        top = presented
    }
    return top
}

private func cfirePresentShareSheet(items: [Any]) -> Int32 {
    if Thread.isMainThread {
        guard let vc = cfireTopViewController() else { return 0 }
        let avc = UIActivityViewController(activityItems: items, applicationActivities: nil)
        if let pop = avc.popoverPresentationController {
            pop.sourceView = vc.view
            pop.sourceRect = CGRect(
                x: vc.view.bounds.midX,
                y: vc.view.bounds.midY,
                width: 1.0,
                height: 1.0
            )
            pop.permittedArrowDirections = []
        }
        vc.present(avc, animated: true)
        return 1
    }
    var ok: Int32 = 0
    DispatchQueue.main.sync {
        guard let vc = cfireTopViewController() else {
            ok = 0
            return
        }
        let avc = UIActivityViewController(activityItems: items, applicationActivities: nil)
        if let pop = avc.popoverPresentationController {
            pop.sourceView = vc.view
            pop.sourceRect = CGRect(
                x: vc.view.bounds.midX,
                y: vc.view.bounds.midY,
                width: 1.0,
                height: 1.0
            )
            pop.permittedArrowDirections = []
        }
        vc.present(avc, animated: true)
        ok = 1
    }
    return ok
}

@_cdecl("cfire_apple_platform_share_supported")
public func cfire_apple_platform_share_supported() -> Int32 {
    return 1
}

@_cdecl("cfire_apple_platform_share_file")
public func cfire_apple_platform_share_file(
    _ pathPtr: UnsafePointer<CChar>?,
    _ titlePtr: UnsafePointer<CChar>?
) -> Int32 {
    guard let pathPtr else { return 0 }
    let path = String(cString: pathPtr)
    guard !path.isEmpty else { return 0 }
    let title = titlePtr.map { String(cString: $0) } ?? ""
    let url = URL(fileURLWithPath: path)
    var items: [Any] = [url]
    if !title.isEmpty {
        items.append(title)
    }
    return cfirePresentShareSheet(items: items)
}

@_cdecl("cfire_apple_platform_share_text")
public func cfire_apple_platform_share_text(
    _ textPtr: UnsafePointer<CChar>?,
    _ titlePtr: UnsafePointer<CChar>?
) -> Int32 {
    guard let textPtr else { return 0 }
    let text = String(cString: textPtr)
    guard !text.isEmpty else { return 0 }
    _ = titlePtr
    return cfirePresentShareSheet(items: [text])
}

@_cdecl("cfire_apple_platform_reveal_file")
public func cfire_apple_platform_reveal_file(_ pathPtr: UnsafePointer<CChar>?) -> Int32 {
    _ = pathPtr
    return 0
}

#elseif os(macOS)
import AppKit

@_cdecl("cfire_apple_platform_share_supported")
public func cfire_apple_platform_share_supported() -> Int32 {
    return 1
}

private func cfireMacShareItems(_ items: [Any]) -> Int32 {
    let present = { () -> Int32 in
        guard let win = NSApp?.keyWindow ?? NSApp?.mainWindow,
              let view = win.contentView else {
            return 0
        }
        let picker = NSSharingServicePicker(items: items)
        let rect = NSRect(x: view.bounds.midX, y: view.bounds.midY, width: 1.0, height: 1.0)
        picker.show(relativeTo: rect, of: view, preferredEdge: .minY)
        return 1
    }
    if Thread.isMainThread {
        return present()
    }
    if NSApp != nil {
        var res: Int32 = 0
        DispatchQueue.main.sync {
            res = present()
        }
        return res
    }
    return 0
}

@_cdecl("cfire_apple_platform_share_file")
public func cfire_apple_platform_share_file(
    _ pathPtr: UnsafePointer<CChar>?,
    _ titlePtr: UnsafePointer<CChar>?
) -> Int32 {
    guard let pathPtr else { return 0 }
    let path = String(cString: pathPtr)
    guard !path.isEmpty else { return 0 }
    _ = titlePtr
    return cfireMacShareItems([URL(fileURLWithPath: path)])
}

@_cdecl("cfire_apple_platform_share_text")
public func cfire_apple_platform_share_text(
    _ textPtr: UnsafePointer<CChar>?,
    _ titlePtr: UnsafePointer<CChar>?
) -> Int32 {
    guard let textPtr else { return 0 }
    let text = String(cString: textPtr)
    guard !text.isEmpty else { return 0 }
    _ = titlePtr
    return cfireMacShareItems([text])
}

@_cdecl("cfire_apple_platform_reveal_file")
public func cfire_apple_platform_reveal_file(_ pathPtr: UnsafePointer<CChar>?) -> Int32 {
    guard let pathPtr else { return 0 }
    let path = String(cString: pathPtr)
    guard !path.isEmpty else { return 0 }
    let url = URL(fileURLWithPath: path)
    NSWorkspace.shared.activateFileViewerSelecting([url])
    return 1
}

#else
@_cdecl("cfire_apple_platform_share_supported")
public func cfire_apple_platform_share_supported() -> Int32 { return 0 }

@_cdecl("cfire_apple_platform_share_file")
public func cfire_apple_platform_share_file(_ pathPtr: UnsafePointer<CChar>?, _ titlePtr: UnsafePointer<CChar>?) -> Int32 {
    _ = pathPtr; _ = titlePtr; return 0
}

@_cdecl("cfire_apple_platform_share_text")
public func cfire_apple_platform_share_text(_ textPtr: UnsafePointer<CChar>?, _ titlePtr: UnsafePointer<CChar>?) -> Int32 {
    _ = textPtr; _ = titlePtr; return 0
}

@_cdecl("cfire_apple_platform_reveal_file")
public func cfire_apple_platform_reveal_file(_ pathPtr: UnsafePointer<CChar>?) -> Int32 {
    _ = pathPtr; return 0
}
#endif
