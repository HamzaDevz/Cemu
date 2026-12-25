package info.cemu.cemu.emulation.input

import android.content.Context
import android.hardware.display.DisplayManager
import android.hardware.input.InputManager
import android.os.Handler
import android.os.Looper
import info.cemu.cemu.common.android.inputdevice.listGameControllers
import info.cemu.cemu.common.android.inputdevice.toControllerInfo
import info.cemu.cemu.common.input.InputDeviceListener
import info.cemu.cemu.nativeinterface.NativeInput

class NativeInputDeviceListener(private val context: Context) {
    private val inputManager
        get() = context.getSystemService(Context.INPUT_SERVICE) as InputManager?

    private val handler = Handler(Looper.getMainLooper())

    private val assignControllers = Runnable { NativeInput.assignControllers() }

    private fun refreshControllers() {
        val gameControllerInfos = listGameControllers()
            .map { it.toControllerInfo() }
            .toTypedArray()

        NativeInput.setControllers(gameControllerInfos)
        NativeInput.trackControllers()
    }

    private val listener = object : InputDeviceListener {
        override fun onInputDeviceChanged() {
            refreshControllers()
            handler.removeCallbacks(assignControllers)
            handler.postDelayed(assignControllers, SETTLE_DELAY_MS)
        }
    }

    private val displayManager
        get() = context.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager?

    // Leaving the dock hands player 1 back to the handheld's own pad, as on a Switch
    private val displayListener = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) {}

        override fun onDisplayChanged(displayId: Int) {}

        override fun onDisplayRemoved(displayId: Int) {
            if (displayManager?.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)
                    ?.isEmpty() == true
            ) {
                NativeInput.returnPlayerOneToBuiltIn()
            }
        }
    }

    fun register() {
        inputManager?.registerInputDeviceListener(listener, null)
        displayManager?.registerDisplayListener(displayListener, null)
        refreshControllers()
        NativeInput.assignControllers()
    }

    fun unregister() {
        handler.removeCallbacks(assignControllers)
        inputManager?.unregisterInputDeviceListener(listener)
        displayManager?.unregisterDisplayListener(displayListener)
    }

    companion object {
        // One gamepad that comes or goes can change several input devices, a few ms apart
        private const val SETTLE_DELAY_MS = 150L
    }
}
