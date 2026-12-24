package com.monkeymod.menu

object Native {
    @JvmStatic external fun inject(pid: Int, path: String): Int
}

// Runs as root via: app_process / com.monkeymod.menu.RootMain <libinjector.so> <pid> <libmonkeymod.so>
object RootMain {
    @JvmStatic
    fun main(args: Array<String>) {
        System.load(args[0])
        val rc = Native.inject(args[1].toInt(), args[2])
        println("inject rc=$rc")
        System.exit(rc)
    }
}
