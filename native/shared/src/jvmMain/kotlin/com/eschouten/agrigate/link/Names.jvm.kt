package com.eschouten.agrigate.link

/** What a [host] is reached by: the system knows the names on the farm network (agrigate-1a2b.local). */
internal suspend fun reachable(host: String): String = host
