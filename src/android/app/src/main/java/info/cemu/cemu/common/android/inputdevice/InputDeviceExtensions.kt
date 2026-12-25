package info.cemu.cemu.common.android.inputdevice

import android.hardware.Sensor
import android.os.Build
import android.os.Vibrator
import android.view.InputDevice
import info.cemu.cemu.common.collections.mapNotNull
import info.cemu.cemu.nativeinterface.NativeInput

fun InputDevice.isGameController(): Boolean {
    if (isVirtual) {
        return false
    }

    return (sources and InputDevice.SOURCE_GAMEPAD)== InputDevice.SOURCE_GAMEPAD
            || (sources and InputDevice.SOURCE_JOYSTICK)== InputDevice.SOURCE_JOYSTICK
            || (sources and InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD
}

fun InputDevice.toControllerInfo(): NativeInput.ControllerInfo {
    require(isGameController())

    return NativeInput.ControllerInfo(
        id = id,
        descriptor = descriptor,
        name = name,
        hasRumble = hasRumble(),
        hasMotion = hasMotion(),
        isBuiltIn = isBuiltIn(),
    )
}

private const val AYN_VENDOR_ID = 0x2020
private const val ODIN_CONTROLLER_NAME = "Odin Controller"

// The Odin's own pad when Android is set to an Xbox pad: named like a real one, told apart by the descriptor Android
// derives from its ids (2020:0112). AYN also copies Bluetooth gamepads under its vendor id, with other descriptors.
private const val ODIN_XBOX_MODE_DESCRIPTOR = "6dc63f813a1022bc62973a1a4c664c4c53b1c2c3"

fun InputDevice.isBuiltIn(): Boolean {
    if (vendorId != AYN_VENDOR_ID) {
        return false
    }

    return name == ODIN_CONTROLLER_NAME
            || descriptor == ODIN_XBOX_MODE_DESCRIPTOR
            && listGameControllers().none { it.name == ODIN_CONTROLLER_NAME }
}

fun InputDevice.isAynCopy() = vendorId == AYN_VENDOR_ID && !isBuiltIn()

fun listGameControllers() = InputDevice.getDeviceIds()
    .mapNotNull { InputDevice.getDevice(it) }
    .filter { it.isGameController() }

fun InputDevice.hasRumble(): Boolean {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        return vibratorManager.vibratorIds.isNotEmpty()
    }

    return false
}

fun InputDevice.hasMotion() =
    hasSensor(Sensor.TYPE_ACCELEROMETER) && hasSensor(Sensor.TYPE_GYROSCOPE)

fun InputDevice.hasSensor(type: Int) = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
    sensorManager.getDefaultSensor(type) != null
} else {
    false
}

fun InputDevice.tryUseVibrator(block: Vibrator.() -> Unit) {
    val vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        vibratorManager.defaultVibrator
    } else {
        @Suppress("DEPRECATION")
        vibrator
    }

    if (!vibrator.hasVibrator()) {
        return
    }

    block(vibrator)
}
