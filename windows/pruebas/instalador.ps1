# SPDX-License-Identifier: AGPL-3.0-only
# Instala, actualiza encima y desinstala, sin preguntas y en una carpeta de prueba: el registro y el menú Inicio tienen que
# quedar como estaban, y lo que el usuario haya dejado en la carpeta, en su sitio.
#   instalador.ps1 INSTALADOR
param([Parameter(Mandatory)][string]$instalador)
$ErrorActionPreference = 'Stop'
$carpeta = Join-Path $env:TEMP "KriptaView prueba ñ $PID"
$acceso = Join-Path ([Environment]::GetFolderPath('Programs')) 'KriptaView.lnk'
if ((Test-Path $acceso) -or (Test-Path 'HKCU:\Software\KriptaView')) { throw 'KriptaView ya está instalado en esta cuenta.' }

# De todos los programas: en una cuenta nueva no están, el instalador las crea y al quitarlo se quedan, vacías
$comunes = 'Classes\.pdf', 'Classes\.pdf\OpenWithProgids', 'Classes\Applications', 'Microsoft\Windows\CurrentVersion\Uninstall' |
    ForEach-Object { "HKEY_CURRENT_USER\Software\$_" }
$fallos = @()
function Falla($que) {
    $script:fallos += $que
    Write-Host "FALLO: $que"
}
function Foto {
    foreach ($k in 'Classes\.pdf', 'Classes\Applications', 'Classes\KriptaView.pdf', 'KriptaView', 'RegisteredApplications', 'Microsoft\Windows\CurrentVersion\Uninstall') {
        $c = "HKCU:\Software\$k"
        if (-not (Test-Path $c)) { continue }
        foreach ($i in @(Get-Item $c) + @(Get-ChildItem $c -Recurse)) {
            $i.Name
            foreach ($v in $i.GetValueNames()) { "$($i.Name) $v=$($i.GetValue($v))" }
        }
    }
}
function Lanzar($programa, $opciones) {
    $p = Start-Process $programa -ArgumentList $opciones -PassThru -Wait
    if ($p.ExitCode) { Falla "$programa ha acabado con $($p.ExitCode)" }
}

$antes = @(Foto)
Lanzar $instalador '/S', "`"/D=$carpeta`""
# Encima de la 2.1.1, que numeraba así sus avisos: ni se quedan ni se toca lo que no es suyo
$avisos = Join-Path $carpeta 'avisos'
$suyos = @(Get-ChildItem $avisos).Name
Set-Content (Join-Path $avisos '5_mio.txt') 'del usuario'
foreach ($f in '5_Quijote-MIT', '6_cmap-resources-BSD', '7_Adobe_Glyph_List', '8_Arimo_Tinos_Cousine_OFL', '9_mingw-w64_winpthreads_GCC') {
    Set-Content (Join-Path $avisos "$f.txt") 'de otra versión'
}
Lanzar $instalador '/S', "`"/D=$carpeta`""
foreach ($c in Compare-Object ($suyos + '5_mio.txt') @(Get-ChildItem $avisos).Name) { Falla "Avisos tras actualizar: $($c.SideIndicator) $($c.InputObject)" }
if (Select-String -Path (Join-Path $avisos '*') -Pattern 'de otra versión' -Encoding utf8) { Falla 'Queda un aviso de otra versión' }
Remove-Item (Join-Path $avisos '5_mio.txt')
foreach ($f in 'KriptaView.exe', 'desinstalar.exe', 'avisos\1_KriptaView_NOTICE.txt', 'avisos\2_LICENSE.txt', 'avisos\4_libdeflate.txt', 'fuentes\OFL.txt') {
    if (-not (Test-Path (Join-Path $carpeta $f))) { Falla "Falta $f" }
}
if (-not (Test-Path $acceso)) { Falla 'Falta el acceso directo' }
Set-Content (Join-Path $carpeta 'mio.txt') 'del usuario'
Lanzar (Join-Path $carpeta 'desinstalar.exe') '/S'
for ($i = 0; $i -lt 100 -and (Test-Path (Join-Path $carpeta 'desinstalar.exe')); $i++) { Start-Sleep -Milliseconds 100 }
Start-Sleep -Milliseconds 500
$queda = @(Get-ChildItem $carpeta -Recurse).Name -join ' '
if ($queda -ne 'mio.txt') { Falla "Queda: $queda" }
function Cambios { # los valores y las claves de dentro van en líneas aparte: de las comunes solo se perdona que estén
    Compare-Object $antes @(Foto) | Where-Object { $_.SideIndicator -ne '=>' -or $_.InputObject -notin $comunes } |
        ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" }
}
function Limpio($cuando) {
    if (Test-Path $acceso) { Falla "Queda el acceso directo, $cuando" }
    foreach ($c in Cambios) { Falla "El registro ha cambiado, ${cuando}: $c" }
}
Limpio 'al desinstalar'
# La comprobación tiene que ver una clave y un valor que se queden
$resto = 'HKCU:\Software\Classes\Applications\KriptaView.exe'
[void](New-Item $resto -Force)
if (-not (Cambios)) { Falla 'No se ve una clave que se queda' }
Remove-Item $resto -Recurse
$resto = 'HKCU:\Software\Classes\.pdf\OpenWithProgids'
[void](New-ItemProperty $resto 'KriptaView.pdf' -Value '')
if (-not (Cambios)) { Falla 'No se ve un valor que se queda' }
Remove-ItemProperty $resto 'KriptaView.pdf'
# En una carpeta con otras cosas, y sin comillas: va dentro de otra y no toca nada
Set-Content (Join-Path $carpeta 'LICENSE') 'de otro'
Set-Content (Join-Path $carpeta 'suyo.viejo') 'de otro'
Lanzar $instalador "/D=$carpeta /S"
$dentro = Join-Path $carpeta 'KriptaView'
if (-not (Test-Path (Join-Path $dentro 'KriptaView.exe'))) { Falla 'No se ha instalado dentro' }
# Al borrar los ajustes, solo lo que escribe el programa: en su carpeta de datos puede haber algo de otro
$datos = Join-Path $carpeta 'datos de prueba'
$env:KRIPTAVIEW_DATOS = $datos
[void](New-Item -ItemType Directory (Join-Path $datos 'portadas'))
foreach ($f in 'ajustes.txt', 'ajustes.txt.12.nuevo', 'recientes.txt', 'apartados.txt', 'portadas\0123456789abcdef.jpg', 'portadas\0123456789abcdef.jpg.12.nuevo',
    'ajeno.ps1', 'portadas\vacaciones-26abc.jpg', 'portadas\ajena.jpg') { Set-Content (Join-Path $datos $f) 'x' }
Lanzar (Join-Path $dentro 'desinstalar.exe') '/S', '/datos'
for ($i = 0; $i -lt 100 -and (Test-Path $dentro); $i++) { Start-Sleep -Milliseconds 100 }
$env:KRIPTAVIEW_DATOS = $null
for ($i = 0; $i -lt 100 -and @(Get-ChildItem $datos -Recurse -File).Count -gt 3; $i++) { Start-Sleep -Milliseconds 100 }
$queda = @(Get-ChildItem $datos -Recurse -File | Sort-Object Name).Name -join ' '
if ($queda -ne 'ajena.jpg ajeno.ps1 vacaciones-26abc.jpg') { Falla "Queda en los datos: $queda" }
Remove-Item -Recurse $datos
Limpio 'al borrar los ajustes'
# Con el acceso directo abierto por otro un momento, se quita igual
Lanzar $instalador '/S', "`"/D=$dentro`""
$otro = [IO.File]::Open($acceso, 'Open', 'Read', 'Read')
Start-Process (Join-Path $dentro 'desinstalar.exe') '/S'
Start-Sleep -Milliseconds 700
$otro.Close()
for ($i = 0; $i -lt 100 -and (Test-Path $dentro); $i++) { Start-Sleep -Milliseconds 100 }
Limpio 'con el acceso directo ocupado'
$queda = @(Get-ChildItem $carpeta -Recurse).Name -join ' '
if ($queda -ne 'LICENSE mio.txt suyo.viejo') { Falla "Queda al final: $queda" }
if ((Get-Content (Join-Path $carpeta 'LICENSE')) -ne 'de otro') { Falla 'Se ha pisado un fichero ajeno' }
Remove-Item -Recurse $carpeta
if ($fallos) { throw "$($fallos.Count) fallos" }
'bien'
