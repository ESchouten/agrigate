// The last 50 things the app or a widget had a machine do (the logbook).
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.json
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
enum class LogKind {
  @SerialName("route") Route,
  @SerialName("dryRun") DryRun,
  @SerialName("planning") Schedule,
  @SerialName("failed") Failed,
  @SerialName("stopped") Stopped,
}

/** [at] in ms since 1970. [route]: "A".."D" for a start and a dry run. [machine]: FarmState.ref. [ms]: how long it took, connecting included. */
@Serializable
data class LogEntry(
  val at: Long,
  val kind: LogKind,
  val title: String,
  val detail: String = "",
  val widget: Boolean = false,
  val route: String? = null,
  @SerialName("robot") val machine: String? = null,
  val ms: Long = 0,
)

object Log {
  private const val KEY = "history"
  const val MAX = 50

  /** Newest first. */
  fun load(store: Store): List<LogEntry> =
    store.getString(KEY)?.let { runCatching { json.decodeFromString<List<LogEntry>>(it) }.getOrNull() } ?: emptyList()

  fun add(store: Store, e: LogEntry): List<LogEntry> = (listOf(e) + load(store)).take(MAX).also { store.putString(KEY, json.encodeToString(it)) }

  fun clear(store: Store) = store.putString(KEY, null)
}
