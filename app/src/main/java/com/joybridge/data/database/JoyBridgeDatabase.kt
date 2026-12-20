package com.joybridge.data.database

import androidx.room.Database
import androidx.room.RoomDatabase

@Database(entities = [ProfileEntity::class], version = 1, exportSchema = false)
abstract class JoyBridgeDatabase : RoomDatabase() {
    abstract fun profileDao(): ProfileDao
}
