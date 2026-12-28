import Foundation
import Carbon.HIToolbox

/// System-wide function-key hotkey (F8–F11) using Carbon's RegisterEventHotKey.
/// This does not require Accessibility/Input Monitoring permission.
final class GlobalHotKeyManager {
    static let shared = GlobalHotKeyManager()

    var onHotKey: (() -> Void)?

    private var hotKeyRef: EventHotKeyRef?
    private var handlerRef: EventHandlerRef?
    private let signature: OSType = 0x5348_4C55 // 'SHLU'

    private init() {
        var eventType = EventTypeSpec(
            eventClass: OSType(kEventClassKeyboard),
            eventKind: UInt32(kEventHotKeyPressed)
        )
        InstallEventHandler(
            GetApplicationEventTarget(),
            { (_, _, _) -> OSStatus in
                DispatchQueue.main.async {
                    GlobalHotKeyManager.shared.onHotKey?()
                }
                return noErr
            },
            1,
            &eventType,
            nil,
            &handlerRef
        )
    }

    @discardableResult
    func register(keyCode: UInt32) -> Bool {
        unregister()
        let hotKeyID = EventHotKeyID(signature: signature, id: 1)
        let status = RegisterEventHotKey(
            keyCode,
            0,
            hotKeyID,
            GetApplicationEventTarget(),
            0,
            &hotKeyRef
        )
        return status == noErr
    }

    func unregister() {
        if let hotKeyRef {
            UnregisterEventHotKey(hotKeyRef)
            self.hotKeyRef = nil
        }
    }
}
