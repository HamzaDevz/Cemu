package info.cemu.cemu.emulation.input

import android.os.Handler
import android.os.Looper
import android.view.KeyEvent
import android.view.MotionEvent
import info.cemu.cemu.common.android.inputdevice.isAynCopy
import info.cemu.cemu.common.android.inputdevice.isBuiltIn
import info.cemu.cemu.common.android.inputdevice.listGameControllers
import info.cemu.cemu.common.android.inputevent.isFromPhysicalController
import info.cemu.cemu.nativeinterface.NativeInput
import kotlin.math.abs

object InputHandler {
    private const val COPY_DELAY_MS = 30L

    private data class Button(val deviceId: Int, val keyCode: Int)

    private val handler = Handler(Looper.getMainLooper())
    private val lastPresses = mutableMapOf<Button, Long>()

    // Lets the gamepad of a press join. AYN's mapping service copies a gamepad under its own vendor id: a press that
    // comes from both within a few ms is one player's, who plays with the real one unless the copy already does.
    fun claimController(event: KeyEvent) {
        val device = event.device
        lastPresses[Button(device.id, event.keyCode)] = event.eventTime

        if (NativeInput.isControllerPlaying(device.descriptor)) {
            return
        }

        val counterparts = listGameControllers()
            .filter { it.name == device.name && it.isAynCopy() != device.isAynCopy() && !it.isBuiltIn() }

        if (counterparts.isEmpty() || device.isBuiltIn()) {
            NativeInput.claimController(device.descriptor)
            return
        }

        // The copy may press its triggers later than the real gamepad does, going by their travel
        if (device.isAynCopy() && (event.keyCode == KeyEvent.KEYCODE_BUTTON_L2 || event.keyCode == KeyEvent.KEYCODE_BUTTON_R2)) {
            return
        }

        handler.postDelayed({
            val counterpart = counterparts.find { other ->
                val otherTime = lastPresses[Button(other.id, event.keyCode)]
                otherTime != null && abs(otherTime - event.eventTime) <= COPY_DELAY_MS
            }
            if (counterpart == null || !device.isAynCopy() && !NativeInput.isControllerPlaying(counterpart.descriptor)) {
                NativeInput.claimController(device.descriptor)
            }
        }, COPY_DELAY_MS)
    }

    fun onKeyEvent(event: KeyEvent): Boolean {
        if (!event.isFromPhysicalController()) {
            return false
        }

        val device = event.device

        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0 && KeyEvent.isGamepadButton(event.keyCode)) {
            claimController(event)
        }

        NativeInput.onControllerKey(
            device.descriptor,
            event.keyCode,
            event.action == KeyEvent.ACTION_DOWN
        )

        return true
    }

    fun onMotionEvent(event: MotionEvent): Boolean {
        if (!event.isFromPhysicalController()) {
            return false
        }

        val device = event.device
        val actionPointerIndex = event.actionIndex
        for (motionRange in device.motionRanges) {
            val axisValue = event.getAxisValue(motionRange.axis, actionPointerIndex)
            val axis = motionRange.axis
            NativeInput.onControllerAxis(device.descriptor, axis, axisValue)
        }

        return true
    }
}
