// The farm in Home Assistant: its machines show up there by themselves, to look at and to make alerts
// with. It goes by way of the MQTT broker that Home Assistant uses (https://www.home-assistant.io/integrations/mqtt),
// and only outward: nothing there tells a machine what to do.
//
//   agrigate/<farm>/status                  online, or offline: the broker says so itself when this program is gone
//   agrigate/<farm>/sources                 GET /api/sources (api/openapi.yaml)
//   agrigate/<farm>/machines/<id>           the machine, as in GET /api/machines
//   agrigate/<farm>/machines/<id>/event     what happened with an animal there, as it happens
//   homeassistant/device/<farm>/config, homeassistant/device/<farm>/<id>/config   what Home Assistant shows of them
//
// All but the events stay at the broker, for a Home Assistant that starts later. Its own list of them also
// tells which machines are no longer the farm's.
package com.eschouten.agrigate.api

import com.eschouten.agrigate.AppVersion
import com.eschouten.agrigate.app.Broker
import com.eschouten.agrigate.app.sourceOf
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.APP_NAME
import com.eschouten.agrigate.ui.Linked
import com.eschouten.agrigate.ui.Shell
import com.eschouten.agrigate.ui.title
import com.hivemq.client.mqtt.datatypes.MqttQos
import com.hivemq.client.mqtt.mqtt3.Mqtt3AsyncClient
import com.hivemq.client.mqtt.mqtt3.Mqtt3Client
import com.hivemq.client.mqtt.mqtt3.exceptions.Mqtt3ConnAckException
import com.hivemq.client.mqtt.mqtt3.message.connect.connack.Mqtt3ConnAckReturnCode
import java.util.concurrent.ConcurrentHashMap
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.future.await
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.serialization.SerializationStrategy
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.decodeFromJsonElement
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonObject

/** Keeps Home Assistant up to date with the [farm] until it is closed; [said] hears how that goes. */
class HomeAssistant(private val broker: Broker, private val farm: Farm, private val said: (Linked) -> Unit) {
  private val top = "agrigate/${broker.id}"
  private val farmConfig = "homeassistant/device/${broker.id}/config"
  private val known = ConcurrentHashMap<String, String>()   // the machines Home Assistant was told of, now or an earlier time: topic to id
  private val sent = mutableMapOf<String, Any>()            // what the broker has of each topic
  @Volatile private var client: Mqtt3AsyncClient? = null
  private val work = CoroutineScope(Dispatchers.IO).launch {
    while (true) {
      try {
        connected { follow(it) }
      } catch (e: CancellationException) {
        throw e
      } catch (e: Exception) {
        tell(Linked(error = why(e)))
      }
      delay(RETRY)
    }
  }

  /** The machines stay in Home Assistant, as unavailable; with [forget] they go. */
  suspend fun close(forget: Boolean = false) {
    work.cancelAndJoin()
    val c = client ?: return
    withTimeoutOrNull(5.seconds) {
      runCatching {
        if (forget) (known.keys.toList() + farmConfig).forEach { c.remove(it) }
        c.send("$top/status", if (forget) "" else "offline")
        if (forget) c.send("$top/sources", "")
        c.disconnect().await()
      }
    }
  }

  /** Runs [work] for as long as the connection is there. */
  private suspend fun connected(work: suspend (Mqtt3AsyncClient) -> Unit) {
    val gone = CompletableDeferred<Unit>()
    val c = Mqtt3Client.builder().identifier(broker.id)
      .serverHost(broker.address.substringBeforeLast(':')).serverPort(broker.address.substringAfterLast(':', "").toIntOrNull() ?: 1883)
      .addDisconnectedListener { gone.complete(Unit) }
      .willPublish().topic("$top/status").payload("offline".toByteArray()).qos(MqttQos.AT_LEAST_ONCE).retain(true).applyWillPublish()
      .let { if (broker.user.isEmpty()) it else it.simpleAuth().username(broker.user).password(broker.password.toByteArray()).applySimpleAuth() }
      .buildAsync()
    c.connect().await()
    client = c
    sent.clear()
    known.clear()
    try {
      c.subscribeWith().topicFilter(configTopic("+")).callback { m -> heard(m.topic.toString(), m.payloadAsBytes.decodeToString()) }.send().await()
      coroutineScope {
        val job = launch { work(c) }
        gone.await()
        job.cancel()
      }
      tell(Linked(error = tr.brokerUnreachable(broker.address)))
    } finally {
      if (gone.isCompleted) client = null
    }
  }

  /** What the broker has for Home Assistant of this farm. */
  private fun heard(topic: String, config: String) {
    val id = runCatching { json.parseToJsonElement(config).jsonObject.getValue("device").jsonObject.getValue("identifiers").jsonPrimitive.content.removePrefix("${broker.id}.") }.getOrNull()
    if (id != null) known[topic] = id else known.remove(topic)
  }

  private suspend fun follow(c: Mqtt3AsyncClient) {
    var before = About(lastEvent = -1)
    var machines = emptyList<Machine>()
    var sources = emptyList<Source>()
    while (true) try {
      val now = farm.about(before.tag, if (before.tag.isEmpty()) 0 else 30)
      if (now.tags.sources != before.tags.sources) {
        val all = farm.ask<JsonObject>("GET", "/api/sources")
        sources = json.decodeFromJsonElement<Sources>(all).sources
        c.keep("$top/sources", all, all["sources"]!!)
        c.keep(farmConfig, farmDevice(now.name ?: APP_NAME))
      }
      if (now.tags.machines != before.tags.machines) {
        val all = farm.ask<JsonObject>("GET", "/api/machines")["machines"] as JsonArray
        machines = json.decodeFromJsonElement(all)
        for ((m, raw) in machines.zip(all)) {
          c.keep(topic(m.id), raw, raw.jsonObject - "updated")
          c.keep(configTopic(slug(m.id)), machineDevice(m))
        }
        c.keep("$top/status", JsonPrimitive("online"))
      }
      // not what was missed while there was no connection: an alert has to be of now
      if (before.lastEvent >= 0 && now.lastEvent != before.lastEvent) for (raw in farm.ask<JsonObject>("GET", "/api/events?after=${before.lastEvent}")["events"] as JsonArray) {
        val e = json.decodeFromJsonElement<Event>(raw)
        if (e.kind in EVENTS) c.send("${topic(e.machine.id)}/event", event(e.kind, raw.jsonObject), retain = false)
      }
      known.filterValues { gone(it, machines, sources) }.keys.forEach { c.remove(it) }
      tell(Linked(machines.size))
      before = now
    } catch (e: FarmError) {   // the farm is opened anew with other settings, or not open yet
      before = before.copy(tag = "")
      delay(3.seconds)
    }
  }

  /** Its source is, or it is another's since two were said to be the same. One that does not answer yet is not gone. */
  private fun gone(id: String, machines: List<Machine>, sources: List<Source>) =
    sources.none { it.id == sourceOf(id) } || machines.any { m -> m.id != id && m.sources.any { id == it.source || id == "${it.source}.${it.id}" } }

  private var told = Linked()

  private fun tell(how: Linked) {
    if (how != told) said(how)
    told = how
  }

  // ---- to the broker ----

  /** Leaves [what] there, unless it has the [same] already. */
  private suspend fun Mqtt3AsyncClient.keep(topic: String, what: JsonElement, same: Any = what) {
    if (sent[topic] == same) return
    send(topic, if (what is JsonPrimitive) what.content else what.toString())
    sent[topic] = same
  }

  private suspend fun Mqtt3AsyncClient.send(topic: String, payload: String, retain: Boolean = true) {
    publishWith().topic(topic).payload(payload.toByteArray()).qos(MqttQos.AT_LEAST_ONCE).retain(retain).send().await()
  }

  /** The machine of this [config] is not the farm's any more: Home Assistant lets it go too. */
  private suspend fun Mqtt3AsyncClient.remove(config: String) {
    for (topic in listOfNotNull(config, known.remove(config)?.let(::topic))) {
      send(topic, "")
      sent -= topic
    }
  }

  private fun why(e: Exception): String {
    val refused = generateSequence<Throwable>(e) { it.cause }.filterIsInstance<Mqtt3ConnAckException>().firstOrNull()?.mqttMessage?.returnCode
    return if (refused == Mqtt3ConnAckReturnCode.NOT_AUTHORIZED || refused == Mqtt3ConnAckReturnCode.BAD_USER_NAME_OR_PASSWORD) tr.brokerRefuses else tr.brokerUnreachable(broker.address)
  }

  private fun topic(machine: String) = "$top/machines/${slug(machine)}"
  private fun configTopic(what: String) = "homeassistant/device/${broker.id}/$what/config"

  /** As a topic takes it. */
  private fun slug(id: String) = id.replace(Regex("[^A-Za-z0-9_-]"), "_")

  // ---- what Home Assistant shows of it: in the app's words, with those of the API next to it for who makes an alert ----

  private fun event(kind: EventKind, e: JsonObject) =
    JsonObject(mapOf("event_type" to JsonPrimitive(tr.event(kind)), "kind" to e.getValue("kind"), "time" to e.getValue("time"), "animal" to e.getValue("animal"))).toString()

  private fun farmDevice(name: String) = device(broker.id, name, null, "$top/sources") {
    part("problem", "binary_sensor", tr.connections, "'ON' if value_json.sources | selectattr('error') | list else 'OFF'",
      "device_class" to "problem", "entity_category" to "diagnostic", attributes = "{'sources': value_json.sources}")
  }

  private fun machineDevice(m: Machine) = device("${broker.id}.${m.id}", title(m), m, topic(m.id)) {
    val serves = m.kind == MachineKind.MilkingRobot || m.kind == MachineKind.FeedingStation
    if (m.kind != MachineKind.Gate) {
      val states = MachineState.entries.filter { it != MachineState.Unknown }.associate { word(MachineState.serializer(), it) to JsonPrimitive(tr.state(it, m.kind)) }
      part("state", "sensor", tr.stateTitle, "${JsonObject(states)}.get(value_json.state)", "device_class" to "enum", "options" to states.values.distinct(),
        "icon" to "mdi:robot-industrial", attributes = "{'word': value_json.state}")
      part("problem", "binary_sensor", tr.attention, "'ON' if value_json.alarms or value_json.asks or value_json.state in ['alarm', 'emergency', 'assistance', 'paused'] else 'OFF'",
        "device_class" to "problem", attributes = "{'alarms': value_json.alarms, 'asks': value_json.asks}")
    }
    if (serves || m.kind == MachineKind.Gate) {
      part("animal", "sensor", tr.lastRead, "value_json.animal and (value_json.animal.number or value_json.animal.name or value_json.animal.responder)", "icon" to "mdi:cow", attributes = "value_json.animal or {}")
      part("event", "event", tr.animalEvent, null, "state_topic" to "${topic(m.id)}/event", "icon" to "mdi:cow", "event_types" to EVENTS.map { JsonPrimitive(tr.event(it)) })
    }
    if (serves) part("visit", "sensor", tr.visitSince, "value_json.visitSince", "device_class" to "timestamp")
    if (m.kind == MachineKind.MilkingRobot) {
      part("milk", "sensor", tr.milk, "value_json.milking and value_json.milking.kg", "device_class" to "weight", "unit_of_measurement" to "kg", "suggested_display_precision" to 0, "state_class" to "measurement")
      part("milkings", "sensor", tr.milkings, "value_json.milking and value_json.milking.count", "icon" to "mdi:counter", "state_class" to "measurement")
      part("failed", "sensor", tr.milkingsFailed, "value_json.milking and value_json.milking.failed", "icon" to "mdi:alert-circle-outline", "state_class" to "measurement")
    }
    if (m.kind == MachineKind.ManureRobot || m.kind == MachineKind.FeedingRobot) {
      part("schedule", "binary_sensor", tr.schedule, "{true: 'ON', false: 'OFF'}.get(value_json.driving and value_json.driving.schedule)", "icon" to "mdi:calendar-clock")
      part("next", "sensor", tr.nextRun, "value_json.driving and value_json.driving.nextRunAt", "device_class" to "timestamp")
      part("route", "sensor", "Route", "value_json.driving and value_json.driving.route", "icon" to "mdi:map-marker-path")
      part("battery", "sensor", tr.battery, "value_json.batteryVolt", "device_class" to "voltage", "unit_of_measurement" to "V", "suggested_display_precision" to 1, "state_class" to "measurement")
    }
  }

  private fun <T> word(of: SerializationStrategy<T>, value: T) = json.encodeToJsonElement(of, value).jsonPrimitive.content

  /** Collects the parts of a device: each says one thing of what is at its topic. */
  private class Parts(val id: String, val topic: String) {
    val all = mutableMapOf<String, JsonObject>()

    /** [value] and [attributes]: expressions of its templates. */
    fun part(key: String, platform: String, name: String, value: String?, vararg more: Pair<String, Any>, attributes: String? = null) {
      all[key] = JsonObject(buildMap {
        put("platform", JsonPrimitive(platform))
        put("unique_id", JsonPrimitive("$id.$key"))
        put("name", JsonPrimitive(name))
        put("state_topic", JsonPrimitive(topic))
        value?.let { put("value_template", JsonPrimitive("{{ $it }}")) }
        attributes?.let {
          put("json_attributes_topic", JsonPrimitive(topic))
          put("json_attributes_template", JsonPrimitive("{{ ($it) | tojson }}"))
        }
        for ((option, set) in more) put(option, if (set is List<*>) JsonArray(set.map { it as JsonPrimitive }) else if (set is Int) JsonPrimitive(set) else JsonPrimitive("$set"))
      })
    }
  }

  private fun device(id: String, name: String, m: Machine?, topic: String, parts: Parts.() -> Unit) = buildJsonObject {
    putJsonObject("device") {
      put("identifiers", id)
      put("name", name)
      if (m != null) {
        put("model", tr.kind(m.kind))
        m.group?.let { put("suggested_area", it) }
        put("via_device", broker.id)
      } else {
        put("sw_version", AppVersion.NAME)
      }
    }
    putJsonObject("origin") {
      put("name", APP_NAME)
      put("sw_version", AppVersion.NAME)
      put("support_url", "https://github.com/ESchouten/agrigate")
    }
    put("availability", JsonArray(listOfNotNull(
      buildJsonObject { put("topic", "$top/status") },
      // one that is only spoken to now and then is as it was then
      if (m == null || m.onRequest) null else buildJsonObject {
        put("topic", topic)
        put("value_template", "{{ 'online' if value_json.online else 'offline' }}")
      },
    )))
    put("availability_mode", "all")
    put("components", JsonObject(Parts(id, topic).apply(parts).all))
  }

  private companion object {
    val RETRY = 10.seconds
    val EVENTS = listOf(EventKind.Identified, EventKind.VisitStarted, EventKind.VisitEnded, EventKind.Refused)
  }
}

/** Shows the app's farm in Home Assistant as its settings say. */
suspend fun Shell.homeAssistant() {
  val farm = object : Farm {
    override suspend fun call(method: String, path: String, body: String) = app.call(method, path, body)
  }
  var before: Broker? = null
  var link: HomeAssistant? = null
  app.state.map { it.settings.homeAssistant to it.settings.language }.distinctUntilChanged().collect { (now, _) ->
    link?.close(forget = !now.on || now.address != before?.address)
    linked(Linked())
    link = if (now.on) HomeAssistant(now, farm, ::linked) else null
    before = now
  }
}
