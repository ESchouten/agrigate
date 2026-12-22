// The herd: a list to search in, and what is known of one animal.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.Animal
import com.eschouten.agrigate.api.moment
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.texts.tr
import kotlinx.coroutines.flow.update

internal fun herdLine(animals: List<Animal>) = listOfNotNull(
  animals.count { it.production == "milking" }.takeIf { it > 0 }?.let { "$it ${tr.production("milking").lowercase()}" },
  animals.count { it.production == "dry" }.takeIf { it > 0 }?.let { "$it ${tr.production("dry").lowercase()}" },
  animals.count { it.production == "young" }.takeIf { it > 0 }?.let { "$it ${tr.production("young").lowercase()}" },
).joinToString(" · ").ifEmpty { "${animals.size}" }

/** An animal in one line: how she is, and [value] at the right. One that no herd knows has no page. */
internal fun Shell.animalRow(s: FarmState, u: Ui, a: Animal, value: String): Row {
  val known = s.animals.firstOrNull { it.key == a.key }
  val more = known ?: a
  return Row(
    "animal-${a.key}", called(more), listOfNotNull(
      tr.production(more.production).takeIf { more.production != "unknown" }, more.daysInMilk?.let { tr.days(it.toInt()) }, tr.reproduction(more.reproduction).takeIf { more.reproduction != "unknown" },
    ).joinToString(" · "), value, Glyph.Animal, testId = "animal-${a.key}", tap = known?.let { { open(u, Screen.OfAnimal(it.key)) } },
  )
}

internal fun Shell.animalsPage(s: FarmState, u: Ui): Page {
  val words = u.search.lowercase().split(' ').filter { it.isNotEmpty() }
  val found = s.animals.filter { a ->
    val text = listOfNotNull(a.number, a.name, a.responder, a.lifeNumber, a.lifeNumber?.filter(Char::isDigit), a.workNumber).joinToString(" ").lowercase()
    words.all { it in text }
  }.sortedWith(compareBy({ it.number?.toLongOrNull() ?: Long.MAX_VALUE }, { it.number }, { it.name }))
  return Page(
    "animals", tr.animals,
    listOf(
      Field("search", tr.searchAnimal, u.search, Field.Kind.Search) { text -> ui.update { it.copy(search = text) } },
      if (found.isEmpty()) Empty(Glyph.Search, tr.noAnimalFound, "", "animals-empty")
      else Rows(if (words.isEmpty()) tr.herdOf(found.size) else tr.foundOf(found.size), found.map { animalRow(s, u, it, it.at?.let { at -> title(at.id, at.name, at.kind) }.orEmpty()) }),
    ),
  )
}

internal fun Shell.animalPage(s: FarmState, u: Ui, a: Animal, now: Long): Page {
  fun row(id: String, label: String, value: String?) = value?.ifEmpty { null }?.let { Row(id, label, value = it) }
  fun day(id: String, label: String, day: String?) = row(id, label, day?.let { Fmt.date(it, now) })
  fun days(id: String, label: String, days: Double?) = row(id, label, days?.let { tr.days(it.toInt()) })
  val at = a.at?.let { at -> s.machines.firstOrNull { it.id == at.id } }
  val sections = listOf(
    Rows(tr.seen, listOfNotNull(a.at?.let { place ->
      Row("at", title(place.id, place.name, place.kind), moment(place.since)?.let { Fmt.whenText(it, now) }.orEmpty(), glyph = glyph(place.kind), tap = at?.let { { open(u, Screen.OfMachine(s.ref(it))) } })
    }), cards = true),
    Rows(tr.milkAndCalving, listOfNotNull(
      row("production", tr.status, tr.production(a.production).takeIf { a.production != "unknown" }), row("lactation", tr.lactation, a.lactation?.let { Fmt.number(it) }),
      days("days-in-milk", tr.inMilk, a.daysInMilk), day("calved", tr.lastCalving, a.calvingDate),
    )),
    Rows(tr.fertility, listOfNotNull(
      row("reproduction", tr.status, tr.reproduction(a.reproduction).takeIf { a.reproduction != "unknown" } ?: a.reproductionRaw), days("pregnant", tr.pregnantSince, a.pregnantDays),
      day("expected", tr.expectedCalving, a.expectedCalving), day("dry-off", tr.dryOff, a.dryOffDate), days("inseminated", tr.sinceInsemination, a.daysSinceInsemination),
      days("heat", tr.sinceHeat, a.daysSinceHeat), row("inseminations", tr.inseminations, a.inseminationsThisLactation?.let { Fmt.number(it) }), day("do-not-breed", tr.doNotBreed, a.doNotBreedDate),
    )),
    Rows(tr.inseminations, a.inseminations.reversed().take(8).mapIndexed { i, x ->
      Row("insemination-$i", x.sireName ?: x.sireCode ?: tr.insemination(x.type), if (x.sireName ?: x.sireCode != null) tr.insemination(x.type) else "", x.date?.let { Fmt.date(it, now) }.orEmpty())
    }),
    Rows(tr.checks, a.pregnancyChecks.reversed().take(8).mapIndexed { i, x -> Row("check-$i", tr.check(x.result), value = x.date?.let { Fmt.date(it, now) }.orEmpty()) }),
    Rows(tr.identity, listOfNotNull(
      row("number", tr.number, a.number), row("life-number", tr.lifeNumber, a.lifeNumber), row("work-number", tr.workNumber, a.workNumber), row("responder", tr.responder, a.responder),
      day("born", tr.born, a.birthDate), row("group", tr.group, a.group),
    )),
  )
  return Page("animal", called(a), sections.filter { it.rows.isNotEmpty() })
}
