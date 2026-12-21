package io.github.mininxd.mc3dr.web

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.theme.MiuixTheme

@Composable
fun SearchDialogModal(
    show: MutableState<Boolean>,
    onSelectSection: (String) -> Unit,
) {
    var query by remember { mutableStateOf("") }
    val q = query.trim().lowercase()

    val matchedSections = remember(q) {
        WebData.DOC_SECTIONS.filter { s ->
            q.isEmpty() ||
                s.title.lowercase().contains(q) ||
                s.summary.lowercase().contains(q) ||
                s.keywords.any { it.contains(q) }
        }
    }
    val matchedCheats = remember(q) {
        if (q.isEmpty()) emptyList()
        else WebData.CHEAT_LIST.filter { c ->
            c.code.lowercase().contains(q) ||
                c.effect.lowercase().contains(q) ||
                c.aliases.any { it.lowercase().contains(q) }
        }.take(6)
    }
    val matchedApis = remember(q) {
        if (q.isEmpty()) emptyList()
        else WebData.SDK_API_METHODS.filter { a ->
            a.name.lowercase().contains(q) ||
                a.signature.lowercase().contains(q) ||
                a.description.lowercase().contains(q)
        }.take(6)
    }
    val matchedFixes = remember(q) {
        if (q.isEmpty()) emptyList()
        else WebData.TROUBLESHOOTING_ITEMS.filter { f ->
            f.question.lowercase().contains(q) || f.answer.lowercase().contains(q)
        }
    }

    SuperDialog(
        show = show,
        title = "Search Settings & Docs",
        summary = "Jump to setup steps, controls, cheats, troubleshooting, or mc3.* SDK APIs",
        onDismissRequest = { show.value = false },
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Mc3SearchInput(
                value = query,
                onValueChange = { query = it },
                placeholder = "e.g. load_mesh, ghosttown, OpenSL ES, green circle",
            )
            Spacer(modifier = Modifier.height(10.dp))

            val hasResults = matchedSections.isNotEmpty() ||
                matchedCheats.isNotEmpty() ||
                matchedApis.isNotEmpty() ||
                matchedFixes.isNotEmpty()

            if (!hasResults) {
                Text(
                    text = "No matching settings or topics found for \"$query\".",
                    fontSize = 13.sp,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                )
            } else {
                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(max = 320.dp),
                    verticalArrangement = Arrangement.spacedBy(2.dp),
                ) {
                    items(matchedSections, key = { "sec_${it.id}" }) { sec ->
                        BasicComponent(
                            title = sec.title,
                            summary = sec.summary,
                            onClick = {
                                show.value = false
                                onSelectSection(sec.id)
                            },
                        )
                        HorizontalDivider()
                    }
                    items(matchedApis, key = { "api_${it.name}" }) { api ->
                        BasicComponent(
                            title = "SDK API: ${api.name}",
                            summary = api.description,
                            onClick = {
                                show.value = false
                                onSelectSection("modding-sdk")
                            },
                        )
                        HorizontalDivider()
                    }
                    items(matchedCheats, key = { "cht_${it.code}" }) { cheat ->
                        BasicComponent(
                            title = "Cheat: ${cheat.code}",
                            summary = cheat.effect,
                            onClick = {
                                show.value = false
                                onSelectSection("cheats")
                            },
                        )
                        HorizontalDivider()
                    }
                    items(matchedFixes, key = { "fix_${it.id}" }) { fix ->
                        BasicComponent(
                            title = "Fix: ${fix.question}",
                            summary = fix.answer,
                            onClick = {
                                show.value = false
                                onSelectSection("troubleshooting")
                            },
                        )
                        HorizontalDivider()
                    }
                }
            }

            Spacer(modifier = Modifier.height(10.dp))
            TextButton(
                text = "Close",
                onClick = { show.value = false },
                modifier = Modifier.fillMaxWidth(),
            )
        }
    }
}
