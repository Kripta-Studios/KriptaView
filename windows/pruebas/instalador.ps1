# SPDX-License-Identifier: AGPL-3.0-only
# Instala, actualiza encima y desinstala, sin preguntas y en una carpeta de prueba: el registro y el menú Inicio tienen que
# quedar como estaban, y lo que el usuario haya dejado en la carpeta, en su sitio.
#   instalador.ps1 INSTALADOR
param([Parameter(Mandatory)][string]$instalador)
$ErrorActionPreference = 'Stop'
$carpeta = Join-Path $env:TEMP "KriptaView prueba ñ $PID"
$acceso = Join-Path ([Environment]::GetFolderPath('Programs')) 'KriptaView.lnk'
if ((Test-Path $acceso) -or (Test-Path 'HKCU:\Software\KriptaView')) { throw 'KriptaView ya está instalado en esta cuenta.' }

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
    if ($p.ExitCode) { throw "$programa ha acabado con $($p.ExitCode)" }
}

$antes = @(Foto)
Lanzar $instalador '/S', "`"/D=$carpeta`""
Lanzar $instalador '/S', "`"/D=$carpeta`""
foreach ($f in 'KriptaView.exe', 'desinstalar.exe', 'avisos\1_KriptaView_NOTICE.txt', 'avisos\2_LICENSE.txt', 'avisos\4_libdeflate.txt', 'fuentes\OFL.txt') {
    if (-not (Test-Path (Join-Path $carpeta $f))) { throw "Falta $f" }
}
if (-not (Test-Path $acceso)) { throw 'Falta el acceso directo' }
Set-Content (Join-Path $carpeta 'mio.txt') 'del usuario'
Lanzar (Join-Path $carpeta 'desinstalar.exe') '/S'
for ($i = 0; $i -lt 100 -and (Test-Path (Join-Path $carpeta 'desinstalar.exe')); $i++) { Start-Sleep -Milliseconds 100 }
Start-Sleep -Milliseconds 500
$queda = @(Get-ChildItem $carpeta -Recurse).Name -join ' '
if ($queda -ne 'mio.txt') { throw "Queda: $queda" }
function Limpio {
    if (Test-Path $acceso) { throw 'Queda el acceso directo' }
    $cambia = Compare-Object $antes @(Foto)
    if ($cambia) { throw "El registro ha cambiado: $($cambia | Out-String)" }
}
Limpio
# En una carpeta con otras cosas, y sin comillas: va dentro de otra y no toca nada
Set-Content (Join-Path $carpeta 'LICENSE') 'de otro'
Set-Content (Join-Path $carpeta 'suyo.viejo') 'de otro'
Lanzar $instalador "/D=$carpeta /S"
$dentro = Join-Path $carpeta 'KriptaView'
if (-not (Test-Path (Join-Path $dentro 'KriptaView.exe'))) { throw 'No se ha instalado dentro' }
# Al borrar los ajustes, solo lo que escribe el programa: en su carpeta de datos puede haber algo de otro
$datos = Join-Path $carpeta 'datos de prueba'
$env:KRIPTAVIEW_DATOS = $datos
[void](New-Item -ItemType Directory (Join-Path $datos 'portadas'))
foreach ($f in 'ajustes.txt', 'ajustes.txt.12.nuevo', 'recientes.txt', 'portadas\0123456789abcdef.jpg', 'portadas\0123456789abcdef.jpg.12.nuevo',
    'ajeno.ps1', 'portadas\vacaciones-26abc.jpg', 'portadas\ajena.jpg') { Set-Content (Join-Path $datos $f) 'x' }
Lanzar (Join-Path $dentro 'desinstalar.exe') '/S', '/datos'
for ($i = 0; $i -lt 100 -and (Test-Path $dentro); $i++) { Start-Sleep -Milliseconds 100 }
$env:KRIPTAVIEW_DATOS = $null
for ($i = 0; $i -lt 100 -and @(Get-ChildItem $datos -Recurse -File).Count -gt 3; $i++) { Start-Sleep -Milliseconds 100 }
$queda = @(Get-ChildItem $datos -Recurse -File | Sort-Object Name).Name -join ' '
if ($queda -ne 'ajena.jpg ajeno.ps1 vacaciones-26abc.jpg') { throw "Queda en los datos: $queda" }
Remove-Item -Recurse $datos
Limpio
# Con el acceso directo abierto por otro un momento, se quita igual
Lanzar $instalador '/S', "`"/D=$dentro`""
$otro = [IO.File]::Open($acceso, 'Open', 'Read', 'Read')
Start-Process (Join-Path $dentro 'desinstalar.exe') '/S'
Start-Sleep -Milliseconds 700
$otro.Close()
for ($i = 0; $i -lt 100 -and (Test-Path $dentro); $i++) { Start-Sleep -Milliseconds 100 }
Limpio
$queda = @(Get-ChildItem $carpeta -Recurse).Name -join ' '
if ($queda -ne 'LICENSE mio.txt suyo.viejo') { throw "Queda: $queda" }
if ((Get-Content (Join-Path $carpeta 'LICENSE')) -ne 'de otro') { throw 'Se ha pisado un fichero ajeno' }
Remove-Item -Recurse $carpeta
'bien'
