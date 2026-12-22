package com.eschouten.agrigate.app

import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals

class FileStoreTest {
  private fun dir() = Files.createTempDirectory("filestore").toFile()

  @Test fun everySaveReplacesTheFile() {
    val f = File(dir(), "settings.json")
    FileStore(f).apply {
      putString("a", "1")
      putString("b", "2")   // the second save once got lost on Windows
      putString("a", null)
    }
    val back = FileStore(f)
    assertEquals(null, back.getString("a"))
    assertEquals("2", back.getString("b"))
    assertEquals(false, File(f.path + ".tmp").exists())
  }

  @Test fun aNewerTmpFromALostSaveIsUsed() {
    val f = File(dir(), "settings.json")
    f.writeText("""{"robots":"old"}""")
    f.setLastModified(1_000_000L)
    File(f.path + ".tmp").writeText("""{"robots":"new"}""")
    assertEquals("new", FileStore(f).getString("robots"))
  }

  /** Next to what Agrigate's Python keeps in the new folder. */
  @Test fun theSettingsOf16Move() {
    val config = dir()
    val (before, now) = listOf("agrigate-clean", "agrigate").map { File(config, it) }
    assertEquals(now, FileStore.folder(config))
    before.mkdirs()
    File(before, "settings.json").writeText("1.6")
    now.mkdirs()
    File(now, "kept.json").writeText("{}")
    repeat(2) { assertEquals(now, FileStore.folder(config)) }
    assertEquals(listOf("kept.json", "settings.json"), now.list()!!.sorted())
    assertEquals(false, before.exists())
  }
}
