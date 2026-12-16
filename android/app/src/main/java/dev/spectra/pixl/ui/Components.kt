package dev.spectra.pixl.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import dev.spectra.pixl.data.PixlCommands

/** карточка в стиле интерфейса брелка: тёмное стекло с тонкой неоновой кромкой */
@Composable
fun NeonCard(
    modifier: Modifier = Modifier,
    glow: Boolean = false,
    padding: PaddingValues = PaddingValues(16.dp),
    content: @Composable ColumnScope.() -> Unit,
) {
    val shape = RoundedCornerShape(24.dp)
    Column(
        modifier
            .clip(shape)
            .background(Brush.verticalGradient(listOf(Neon.CardHi, Neon.Card)))
            .border(
                BorderStroke(1.dp, if (glow) Neon.accent else SolidColor(Neon.Line)),
                shape
            )
            .padding(padding),
        content = content
    )
}

@Composable
fun SectionTitle(text: String, modifier: Modifier = Modifier, trailing: @Composable RowScope.() -> Unit = {}) {
    Row(modifier.fillMaxWidth().padding(top = 4.dp, bottom = 10.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(width = 4.dp, height = 18.dp).clip(CircleShape).background(Neon.accent))
        Spacer(Modifier.width(10.dp))
        Text(text, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
        trailing()
    }
}

/** главная кнопка-капсула с градиентом */
@Composable
fun GlowButton(
    text: String,
    icon: ImageVector? = null,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val sc by animateFloatAsState(if (pressed) 0.96f else 1f, label = "press")
    Row(
        modifier
            .scale(sc)
            .clip(CircleShape)
            .background(if (enabled) Neon.accentH else SolidColor(Neon.Line))
            .clickable(interactionSource = src, indication = null, enabled = enabled, onClick = onClick)
            .padding(horizontal = 22.dp, vertical = 16.dp),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (icon != null) {
            Icon(icon, null, tint = if (enabled) Neon.Bg else Neon.Dim, modifier = Modifier.size(22.dp))
            Spacer(Modifier.width(10.dp))
        }
        Text(
            text,
            color = if (enabled) Neon.Bg else Neon.Dim,
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

/** второстепенная кнопка-капсула */
@Composable
fun GhostButton(
    text: String,
    icon: ImageVector? = null,
    modifier: Modifier = Modifier,
    active: Boolean = false,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    val bg by animateColorAsState(if (active) Neon.Cyan.copy(alpha = 0.16f) else Neon.CardHi, label = "bg")
    Row(
        modifier
            .clip(CircleShape)
            .background(bg)
            .border(1.dp, if (active) Neon.Cyan else Neon.Line, CircleShape)
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.Center
    ) {
        if (icon != null) {
            Icon(icon, null, tint = if (active) Neon.Cyan else Neon.Text, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(6.dp))
        }
        Text(
            text,
            color = if (!enabled) Neon.Dim else if (active) Neon.Cyan else Neon.Text,
            style = MaterialTheme.typography.labelLarge,
            maxLines = 1
        )
    }
}

/** горизонтальный ряд выбора (сегменты) */
@Composable
fun <T> PillSelector(items: List<T>, selected: T, label: (T) -> String, icon: (T) -> ImageVector?, onSelect: (T) -> Unit) {
    Row(
        Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        items.forEach { item ->
            GhostButton(label(item), icon(item), active = item == selected) { onSelect(item) }
        }
    }
}

/** поле ввода с подсчётом места (брелок считает байты: русская буква весит 2) */
@Composable
fun BudgetField(
    value: String,
    onValue: (String) -> Unit,
    label: String,
    maxBytes: Int,
    modifier: Modifier = Modifier,
    placeholder: String = "",
    singleLine: Boolean = true,
    minLines: Int = 1,
) {
    val used = PixlCommands.utf8Len(value)
    Column(modifier.fillMaxWidth()) {
        OutlinedTextField(
            value = value,
            onValueChange = { v -> onValue(if (PixlCommands.utf8Len(v) <= maxBytes) v else PixlCommands.cutString(v, maxBytes)) },
            label = { Text(label) },
            placeholder = { Text(placeholder, color = Neon.Dim.copy(alpha = 0.6f)) },
            singleLine = singleLine,
            minLines = minLines,
            shape = RoundedCornerShape(18.dp),
            modifier = Modifier.fillMaxWidth(),
            colors = OutlinedTextFieldDefaults.colors(
                focusedBorderColor = Neon.Cyan,
                unfocusedBorderColor = Neon.Line,
                focusedLabelColor = Neon.Cyan,
                cursorColor = Neon.Cyan,
                focusedContainerColor = Neon.Bg.copy(alpha = 0.5f),
                unfocusedContainerColor = Neon.Bg.copy(alpha = 0.5f),
            )
        )
        Row(Modifier.fillMaxWidth().padding(top = 6.dp, start = 6.dp, end = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            LinearProgressIndicator(
                progress = { (used.toFloat() / maxBytes).coerceIn(0f, 1f) },
                modifier = Modifier.weight(1f).height(4.dp).clip(CircleShape),
                color = if (used > maxBytes * 0.9) Neon.Pink else Neon.Cyan,
                trackColor = Neon.Line,
                drawStopIndicator = {}
            )
            Spacer(Modifier.width(10.dp))
            Text("место: ${maxBytes - used}", style = MaterialTheme.typography.labelMedium, color = Neon.Dim)
        }
    }
}

@Composable
fun Hint(text: String, modifier: Modifier = Modifier, color: Color = Neon.Dim) {
    Text(text, style = MaterialTheme.typography.bodyMedium, color = color, modifier = modifier)
}

@Composable
fun IconBadge(icon: ImageVector, tint: Color = Neon.Cyan, size: Int = 44) {
    Box(
        Modifier.size(size.dp).clip(RoundedCornerShape((size / 3).dp)).background(tint.copy(alpha = 0.14f)),
        contentAlignment = Alignment.Center
    ) {
        Icon(icon, null, tint = tint, modifier = Modifier.size((size * 0.55f).dp))
    }
}

@Composable
fun Gap(h: Int) = Spacer(Modifier.height(h.dp))
