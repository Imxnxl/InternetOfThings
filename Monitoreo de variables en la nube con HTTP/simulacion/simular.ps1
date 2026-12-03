<#
  simular.ps1 - Corre la practica sin placa y guarda los registros en docs/evidencias.

  El firmware (firmware/monitor_http) se compila con el target "linux" de
  ESP-IDF dentro del contenedor oficial de Espressif (Docker) y se ejecuta ahi:
  es el mismo main.c y el mismo esp_http_client que en la placa, pero las
  variables salen de plataforma_simulada.c y la red es la del PC.
  El servidor (servidor/servidor.py) corre en Windows; desde el contenedor se
  alcanza como host.docker.internal:8080.

  Etapas (cada una se puede saltar con -Solo):
    placa    compila para esp32c6 (comprueba que compila y anota el tamano)
    normal   40 envios cada 20 s (13 min) con el servidor normal
    casos    6 envios cada 5 s contra: servidor con limite de 15 s,
             servidor con otra clave y sin servidor

  Requisitos: Docker Desktop encendido y Python 3 en el PATH.
  Uso:  .\simulacion\simular.ps1            (desde la carpeta de la practica)
        .\simulacion\simular.ps1 -Solo casos
#>
param([ValidateSet('todo', 'placa', 'normal', 'casos')][string]$Solo = 'todo')
$ErrorActionPreference = 'Stop'

$practica = Split-Path $PSScriptRoot -Parent
$evid     = Join-Path $practica 'docs\evidencias'
$datos    = Join-Path $practica 'servidor\datos'
$imagen   = 'espressif/idf:v6.1'
$clave    = 'SIMULACION0HTTP0'           # la de sdkconfig.defaults.linux
New-Item -ItemType Directory -Force $evid, $datos | Out-Null

# Ejecuta un comando de bash en el contenedor de ESP-IDF, con la practica
# montada en /practica y el proyecto como directorio de trabajo.
function Invoke-Idf([string]$comando, [string]$registro) {
    # El entorno de ESP-IDF se activa en silencio para que el registro tenga
    # solo la salida del programa; 2>&1 dentro de bash junta errores y salida.
    $argumentos = @('run', '--rm', '-v', "${practica}:/practica", '-w', '/practica/firmware/monitor_http',
                    '--entrypoint', 'bash', $imagen, '-c',
                    ". `$IDF_PATH/export.sh > /dev/null 2>&1; ( $comando ) 2>&1")
    & docker @argumentos | Tee-Object -FilePath $registro
    if ($LASTEXITCODE -ne 0) { throw "docker termino con codigo $LASTEXITCODE" }
}

# Arranca servidor.py en segundo plano; devuelve el proceso.
function Start-Servidor([string]$claveServidor, [string]$carpeta, [double]$periodo = 15) {
    $salida = Join-Path $carpeta 'servidor_consola.log'
    New-Item -ItemType Directory -Force $carpeta | Out-Null
    $p = Start-Process python -PassThru -WindowStyle Hidden -RedirectStandardOutput $salida `
        -ArgumentList @('-u', "`"$practica\servidor\servidor.py`"", '--clave', $claveServidor,
                        '--periodo-minimo', $periodo, '--datos', "`"$carpeta`"")
    Start-Sleep 2
    return $p
}

# ESP-IDF agrega solo sdkconfig.defaults.linux despues de sdkconfig.defaults.
# Compilacion para linux: build_<nombre>/ y sdkconfig.<nombre> propios, para
# no mezclarse con la compilacion de la placa (build/ y sdkconfig).
function Get-ComandoLinux([string]$nombre, [string]$defaults) {
    "idf.py --preview -B build_$nombre -D SDKCONFIG=sdkconfig.$nombre " +
    "-D SDKCONFIG_DEFAULTS='$defaults' set-target linux > /dev/null && " +
    "idf.py -B build_$nombre -D SDKCONFIG=sdkconfig.$nombre -D SDKCONFIG_DEFAULTS='$defaults' build > /dev/null && " +
    "echo '== compilado para linux ==' && ./build_$nombre/monitor_http.elf"
}

if ($Solo -in 'todo', 'placa') {
    Write-Host '== Placa: compilando para esp32c6 =='
    Invoke-Idf ('idf.py set-target esp32c6 > /dev/null 2>&1 && idf.py build 2>&1 | tail -n 4 && ' +
                'idf.py size 2>&1 | tail -n 25') (Join-Path $evid 'esp32c6_compilacion.txt')
}

if ($Solo -in 'todo', 'normal') {
    Write-Host '== Normal: 40 envios cada 20 s =='
    $carpeta = Join-Path $datos 'normal'
    $servidor = Start-Servidor $clave $carpeta
    try {
        Invoke-Idf (Get-ComandoLinux 'linux' 'sdkconfig.defaults') `
            (Join-Path $evid 'simulacion_consola.txt')
    } finally { Stop-Process -Id $servidor.Id -Force }
    Copy-Item (Join-Path $carpeta 'canal.csv') (Join-Path $evid 'simulacion_canal.csv') -Force
    Copy-Item (Join-Path $carpeta 'peticiones.log') (Join-Path $evid 'simulacion_peticiones.log') -Force
}

if ($Solo -in 'todo', 'casos') {
    $defaults = 'sdkconfig.defaults;../../simulacion/casos_limite.defaults'
    $comando = Get-ComandoLinux 'casos' $defaults

    Write-Host '== Casos 1/3: envios cada 5 s, el servidor exige 15 s =='
    $carpeta = Join-Path $datos 'casos_limite'
    $servidor = Start-Servidor $clave $carpeta
    try { Invoke-Idf $comando (Join-Path $evid 'casos_1_muy_seguido.txt') }
    finally { Stop-Process -Id $servidor.Id -Force }
    Copy-Item (Join-Path $carpeta 'peticiones.log') (Join-Path $evid 'casos_1_peticiones.log') -Force

    Write-Host '== Casos 2/3: el servidor tiene otra clave =='
    $carpeta = Join-Path $datos 'otra_clave'
    $servidor = Start-Servidor 'OTRACLAVE0000000' $carpeta 0
    try { Invoke-Idf $comando (Join-Path $evid 'casos_2_clave_incorrecta.txt') }
    finally { Stop-Process -Id $servidor.Id -Force }

    Write-Host '== Casos 3/3: sin servidor =='
    Invoke-Idf $comando (Join-Path $evid 'casos_3_sin_servidor.txt')
}
Write-Host "Listo. Registros en $evid"
