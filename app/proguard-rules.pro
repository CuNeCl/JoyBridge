# kotlinx.serialization
-keepattributes *Annotation*, InnerClasses
-dontnote kotlinx.serialization.**
-keepclassmembers class com.joybridge.** {
    *** Companion;
}
-keepclasseswithmembers class com.joybridge.** {
    kotlinx.serialization.KSerializer serializer(...);
}
