package info.cemu.cemu.emulation

import android.view.KeyEvent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.nativeKeyCode
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreInterceptKeyBeforeSoftKeyboard
import androidx.compose.ui.input.key.type
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import info.cemu.cemu.common.ui.localization.tr
import info.cemu.cemu.nativeinterface.NativeSwkbd

private val GAMEPAD_LETTERS = ('a'..'z') + ('A'..'Z') + ('0'..'9')

// Up and down pick the last letter, right adds one and left removes it. Returns null for any other key.
private fun editWithGamepad(text: String, maxLength: Int, keyCode: Int): String? {
    fun step(by: Int): String {
        val last = text.lastOrNull() ?: return "A"
        val index = GAMEPAD_LETTERS.indexOf(last)
        return text.dropLast(1) + GAMEPAD_LETTERS[(index + by).mod(GAMEPAD_LETTERS.size)]
    }

    return when (keyCode) {
        KeyEvent.KEYCODE_DPAD_UP -> step(-1)
        KeyEvent.KEYCODE_DPAD_DOWN -> step(1)
        KeyEvent.KEYCODE_DPAD_LEFT -> text.dropLast(1)
        KeyEvent.KEYCODE_DPAD_RIGHT -> when {
            text.isEmpty() -> "A"
            maxLength > 0 && text.length >= maxLength -> text
            else -> text + 'a'
        }

        else -> null
    }
}

@Composable
fun EmulationTextInputDialog() {
    val swkbdState = NativeSwkbd.SwkbdState.data.collectAsState()

    val swkbdStateData = swkbdState.value

    fun onDone() {
        if (swkbdStateData?.text?.isNotEmpty() == true) {
            NativeSwkbd.onFinishedInputEdit()
        }
    }

    if (swkbdStateData != null) {
        Dialog(onDismissRequest = {}) {
            Card(
                colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surfaceContainer),
                shape = RoundedCornerShape(16.dp),
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp)
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OutlinedTextField(
                        modifier = Modifier
                            .fillMaxWidth()
                            .onPreInterceptKeyBeforeSoftKeyboard { event ->
                                val keyCode = event.key.nativeKeyCode
                                val isDown = event.type == KeyEventType.KeyDown
                                val edited = editWithGamepad(swkbdStateData.text, swkbdStateData.maxLength, keyCode)
                                when {
                                    edited != null -> if (isDown) NativeSwkbd.SwkbdState.updateText(edited)
                                    KeyEvent.isGamepadButton(keyCode) -> if (!isDown) onDone()
                                    else -> return@onPreInterceptKeyBeforeSoftKeyboard false
                                }
                                true
                            },
                        value = swkbdStateData.text,
                        placeholder = { Text(tr("Input text")) },
                        onValueChange = { NativeSwkbd.SwkbdState.updateText(it) },
                        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                        keyboardActions = KeyboardActions(onDone = { onDone() }),
                        singleLine = true,
                        supportingText = {
                            Row {
                                Text(
                                    text = "Manette : ↑↓ lettre, → suivante, ← effacer, A valider",
                                    modifier = Modifier.weight(1f)
                                )
                                if (swkbdStateData.maxLength > 0) {
                                    Text("${swkbdStateData.text.length} / ${swkbdStateData.maxLength}")
                                }
                            }
                        },
                    )
                    TextButton(
                        modifier = Modifier.align(Alignment.End),
                        enabled = swkbdStateData.text.isNotEmpty(),
                        onClick = { onDone() },
                    ) {
                        Text(tr("Done"))
                    }
                }
            }
        }
    }
}
