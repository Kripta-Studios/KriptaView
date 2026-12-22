# El puente busca por nombre los métodos nativos y los de Escucha.
-keep class com.kriptastudios.kriptaview.Nucleo { native <methods>; }
-keep class com.kriptastudios.kriptaview.Nucleo$Escucha { *; }
-keepclassmembers class * extends com.kriptastudios.kriptaview.Nucleo$Escucha {
    java.lang.Object crearTextura(java.lang.Object, int, int);
    void quitarTextura(java.lang.Object);
    void repintar();
    void busqueda(int);
}
-keepattributes SourceFile,LineNumberTable
-renamesourcefileattribute KV
-repackageclasses ''
-allowaccessmodification
