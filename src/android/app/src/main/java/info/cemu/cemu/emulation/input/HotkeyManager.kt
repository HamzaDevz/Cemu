package info.cemu.cemu.emulation.input

import android.view.KeyEvent
import info.cemu.cemu.common.android.inputevent.isFromPhysicalController
import info.cemu.cemu.common.settings.HotkeyAction
import info.cemu.cemu.common.settings.HotkeyCombo
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlin.collections.iterator

object HotkeyManager {
    // Per device: Select on one gamepad and Start on another are no combo
    private val pressedKeys: MutableMap<Int, MutableSet<Int>> = mutableMapOf()
    private val activeActions: MutableSet<HotkeyAction> = mutableSetOf()

    private var hotkeyMappings: Map<HotkeyAction, HotkeyCombo> = emptyMap()
    fun setHotkeyMappings(hotkeyMappings: Map<HotkeyAction, HotkeyCombo>) {
        this.hotkeyMappings = hotkeyMappings
    }

    fun onKeyEvent(keyEvent: KeyEvent) {
        if (!keyEvent.isFromPhysicalController()) {
            return
        }

        val deviceKeys = pressedKeys.getOrPut(keyEvent.deviceId) { mutableSetOf() }
        if (keyEvent.action == KeyEvent.ACTION_DOWN) {
            deviceKeys.add(keyEvent.keyCode)
        } else {
            deviceKeys.remove(keyEvent.keyCode)
        }

        checkHotkeys()
    }

    private fun checkHotkeys() {
        for ((action, combo) in hotkeyMappings) {
            val comboKeys = combo.keys

            val isActive = pressedKeys.values.any { it.containsAll(comboKeys) }

            if (!isActive) {
                activeActions.remove(action)
                continue
            }

            if (activeActions.add(action)) {
                _actions.tryEmit(action)
            }
        }
    }


    private val _actions =
        MutableSharedFlow<HotkeyAction>(
            extraBufferCapacity = 1,
            onBufferOverflow = BufferOverflow.DROP_OLDEST
        )
    val actions = _actions.asSharedFlow()
}