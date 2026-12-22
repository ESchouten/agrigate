// The farm of another Agrigate, over the network: for the web page, whose farm is the computer that serves it.
package com.eschouten.agrigate.api

import io.ktor.client.HttpClient
import io.ktor.client.request.bearerAuth
import io.ktor.client.request.request
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpMethod
import kotlinx.coroutines.CancellationException

/** [base]: "http://agrigate-clean-1a2b.local:8080"; [code]: its access code. */
class HttpFarm(private val base: String, private val code: String) : Farm {
  private val http = HttpClient()

  override suspend fun call(method: String, path: String, body: String): Answer = try {
    val answer = http.request(base + path) {
      this.method = HttpMethod.parse(method)
      if (code.isNotEmpty()) bearerAuth(code)
      if (body.isNotEmpty()) setBody(body)
    }
    Answer(answer.status.value, answer.bodyAsText())
  } catch (e: CancellationException) {
    throw e
  } catch (e: Throwable) {   // in a browser a failed fetch is an Error
    refused(502, "unreachable", e.message ?: e.toString())
  }

  override suspend fun close() = http.close()
}
