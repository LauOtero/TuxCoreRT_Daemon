# Protocolo de control `tuxcorertd`

**Contrato binario estable entre el daemon `tuxcorertd` y sus clientes
(`libtuxcorertd`, `libtuxwarp`, herramientas de operador).**

Definido en [`include/tuxcorert/tuxcorertd_proto.h`](../include/tuxcorert/tuxcorertd_proto.h).

---

## 1. Principios de diseño

- **Transporte:** socket de dominio Unix `SOCK_STREAM` (local, sin red).
- **Mensaje POD de tamaño fijo:** `tuxcorertd_msg_t`. El *framing* consiste en **un
  único `write`/`read` de exactamente `sizeof(tuxcorertd_msg_t)` = 680 bytes**. No hay
  longitudes variables ni delimitadores: el parseo es `O(1)`.
- **Sin punteros:** el mensaje es copiable por valor y seguro entre espacios de
  direcciones. El daemon **nunca** confía en punteros del cliente.
- **Sin asignación dinámica:** ni al codificar ni al validar (acotado por campos
  fijos).
- **Credenciales por el kernel:** el daemon obtiene UID/PID del socket
  (`SO_PEERCRED` en Linux, `LOCAL_PEERPID` + `getpeereid` en macOS). El campo
  `pid` del mensaje es **informativo**, no una autoridad.
- **Versionado explícito:** `magic` + `version` permiten rechazar mensajes de
  otra versión o basura.

> **Compatibilidad.** Este archivo se replica en `libtuxwarp` como
> `include/platform/tuxcorertd_proto.h`. **Ambas copias deben compartir
> `TUXCORERTD_PROTO_VERSION`.** Al añadir comandos o campos, incremente la versión y
> actualice las dos copias.

---

## 2. Constantes

| Constante | Valor | Significado |
|-----------|-------|-------------|
| `TUXCORERTD_PROTO_MAGIC` | `0x54585244` | `'T''X''R''D'` (little-endian). |
| `TUXCORERTD_PROTO_VERSION` | `0x0002` | Versión actual (MAYOR.MENOR empaquetado en 16 bits): **v0.2**, broker de núcleos. |
| `TUXCORERTD_PROTO_VERSION_MAJOR` | `0` | Componente mayor de la versión. |
| `TUXCORERTD_PROTO_VERSION_MINOR` | `2` | Componente menor de la versión. |
| `TUXCORERTD_MAX_CPUS` | `128` | Capacidad de `cpus[]` y máximo de CPUs. |
| `TUXCORERTD_TEXT_LEN` | `128` | Longitud del texto de diagnóstico. |
| `TUXCORERTD_APP_NAME_LEN` | `64` | Longitud máxima (sin NUL) del nombre de aplicación dueña de un lease. |
| `TUXCORERTD_SOCKET_PATH_DEFAULT` | `/run/tuxcorertd.sock` | Ruta primaria. |
| `TUXCORERTD_SOCKET_PATH_ALT` | `/var/run/tuxcorertd.sock` | Alternativa. |
| `TUXCORERTD_SOCKET_PATH_USER` | `/tmp/tuxcorertd.sock` | Sin privilegios. |

El daemon publica en la **primera** ruta en la que pueda hacer `bind`; los
clientes prueban en el mismo orden.

---

## 3. Estructura del mensaje

```c
typedef struct {
    uint32_t magic;                   /* TUXCORERTD_PROTO_MAGIC                  */
    uint16_t version;                 /* TUXCORERTD_PROTO_VERSION                */
    uint16_t cmd;                     /* tuxcorertd_cmd_t                        */
    uint32_t seq;                     /* id de transacción (eco en resp.)    */
    int32_t  status;                  /* tuxcorertd_err_t (0 = OK)               */
    uint32_t profile;                 /* tuxcorertd_profile_t solicitado/activo  */
    uint32_t session;                 /* id de lease asignado (respuestas)   */
    uint32_t flags;                   /* TUXCORERTD_FLAG_*                       */
    int32_t  pid;                     /* informativo: PID del cliente        */
    uint32_t state;                   /* tuxcorertd_state_t (respuestas)         */
    uint32_t n_cpus;                  /* nº de elementos válidos en cpus[]   */
    uint32_t cpus[TUXCORERTD_MAX_CPUS];   /* CPUs solicitadas (vacío = auto)     */
    char     text[TUXCORERTD_TEXT_LEN];   /* diagnóstico legible (NUL-term.)     */
} tuxcorertd_msg_t;                       /* sizeof == 680 bytes                 */
```

**Disposición:** todos los campos están alineados a 4 bytes, sin *padding*
implícito (4+2+2+4+…), y el tamaño total es 680 bytes (múltiplo de 4). La
secuencia `magic`/`version`/`cmd` ocupa los primeros 8 bytes.

> **Reutilización de campos (broker v0.2).** El POD conserva su tamaño fijo: los
> comandos **no** añaden campos, sino que reutilizan `cpus[]`, `flags`, `pid`,
> `session` y `text` con una semántica que **depende de `cmd`** (igual que
> `seq` ya se reutiliza como nº de leases en `STATUS`). La codificación exacta de
> `ACQUIRE`, `QUERY` y `COREINFO` se detalla en la §9 «Broker de núcleos».

---

## 4. Comandos (`cmd`)

| Valor | Nombre | Dirección | Efecto |
|-------|--------|-----------|--------|
| 1 | `TUXCORERTD_CMD_HELLO` | cliente→daemon | Handshake: verifica versión. **No** cambia estado. |
| 2 | `TUXCORERTD_CMD_ACQUIRE` | cliente→daemon | Crea un *lease* de perfil (activa configuración). |
| 3 | `TUXCORERTD_CMD_RELEASE` | cliente→daemon | Libera el *lease* de esta conexión. |
| 4 | `TUXCORERTD_CMD_STATUS` | cliente→daemon | Consulta el estado agregado. |
| 5 | `TUXCORERTD_CMD_PING` | cliente→daemon | *Liveness*, sin efectos. |
| 6 | `TUXCORERTD_CMD_SHUTDOWN` | cliente→daemon | Orden administrativa (sólo root): restaurar y salir. |
| 7 | `TUXCORERTD_CMD_QUERY` | cliente→daemon | v0.2: lista los núcleos libres del pool dedicable (broker). |
| 8 | `TUXCORERTD_CMD_COREINFO` | cliente→daemon | v0.2: detalle de un núcleo (uso, dueño, perfil, topología). |
| 9 | `TUXCORERTD_CMD_DEEP` | cliente→daemon | **Mejora #4**: solicita el estado actual del aislamiento profundo (RT throttling, workqueues, P-states, NIC). La respuesta `TUXCORERTD_RSP_DEEP` incluye máscaras y estados. |
| 10 | `TUXCORERTD_CMD_AUDIT` | cliente→daemon | **Mejora #5**: solicita el estado actual de la auditoría hardware (cuentas SMI, brechas, estado eBPF). La respuesta `TUXCORERTD_RSP_AUDIT` incluye el contador de brechas y el pico máximo. |
| 128 | `TUXCORERTD_RSP_OK` | daemon→cliente | Operación completada (`status = 0`). |
| 129 | `TUXCORERTD_RSP_ERROR` | daemon→cliente | Operación fallida (`status = tuxcorertd_err_t`). |
| 130 | `TUXCORERTD_RSP_STATUS` | daemon→cliente | Respuesta a `STATUS` (campo `text` con resumen). |
| 131 | `TUXCORERTD_RSP_CORES` | daemon→cliente | v0.2: respuesta a `QUERY`/`COREINFO` (broker de núcleos). |
| 132 | `TUXCORERTD_RSP_AUDIT` | daemon→cliente | **Mejora #5**: respuesta a `AUDIT` con estado de auditoría SMI/eBPF. |
| 133 | `TUXCORERTD_RSP_DEEP` | daemon→cliente | **Mejora #4**: respuesta a `DEEP` con estado de aislamiento profundo. |

---

## 5. Perfiles (`profile`)

| Valor | Nombre | Efecto |
|-------|--------|--------|
| 0 | `TUXCORERTD_PROFILE_NONE` | Sin cambios: kernel en estado normal. |
| 1 | `TUXCORERTD_PROFILE_LOW_LATENCY` | Latencia mínima: cpuset aislado + IRQ + governor + C-states (+ THP en el backend). |
| 2 | `TUXCORERTD_PROFILE_THROUGHPUT` | Máximo caudal: cpuset aislado + IRQ, sin forzar latencia. |

En `ACQUIRE`, un `profile = 0` se interpreta como `LOW_LATENCY`. Cualquier otro
valor es `TUXCORERTD_E_INVALID`.

---

## 6. Estado agregado (`state`)

| Valor | Nombre | Significado |
|-------|--------|-------------|
| 0 | `TUXCORERTD_STATE_OFF` | Ninguna configuración activa (kernel normal). |
| 1 | `TUXCORERTD_STATE_OK` | Configuración aplicada en su máximo disponible. |
| 2 | `TUXCORERTD_STATE_DEGRADED` | Aplicada parcialmente (faltan permisos o *features*). |

### 6.1 Estado de un núcleo (`tuxcorertd_core_state_t`, sólo en `COREINFO`)

Es un enumerado **distinto** del estado agregado: describe el uso de **un núcleo
concreto** (campo `state` de la respuesta a `COREINFO`).

| Valor | Nombre | Significado |
|-------|--------|-------------|
| 0 | `TUXCORERTD_CORE_FREE` | Núcleo disponible (del pool dedicable y sin dueño). |
| 1 | `TUXCORERTD_CORE_USED` | Reservado por un *lease* (hay dueño: PID/UID/app). |
| 2 | `TUXCORERTD_CORE_HOUSEKEEPING` | Nunca aislable (periféricos/IRQ; incluye el núcleo de CPU0). |

---

## 7. Errores (`status`)

| Valor | Nombre | Significado |
|-------|--------|-------------|
| 0 | `TUXCORERTD_OK` | Sin error. |
| −1 | `TUXCORERTD_E_PROTO` | Mensaje corrupto (magic/estructura). |
| −2 | `TUXCORERTD_E_VERSION` | Versión de protocolo incompatible. |
| −3 | `TUXCORERTD_E_INVALID` | Parámetros inválidos. |
| −4 | `TUXCORERTD_E_NOTSUP` | Operación no soportada en esta plataforma. |
| −5 | `TUXCORERTD_E_PERM` | Faltan privilegios/capacidades. |
| −6 | `TUXCORERTD_E_BUSY` | Recurso ocupado (p. ej. tabla de leases llena). |
| −7 | `TUXCORERTD_E_IO` | Error de E/S. |
| −8 | `TUXCORERTD_E_NOTFOUND` | No existe lease/sesión. |
| −9 | `TUXCORERTD_E_INTERNAL` | Fallo interno del daemon. |

---

## 8. Banderas (`flags`)

| Valor | Nombre | Significado |
|-------|--------|-------------|
| `0x0000` | `TUXCORERTD_FLAG_NONE` | Sin banderas. |
| `0x0001` | `TUXCORERTD_FLAG_FORCE` | Re-aplicar aunque el perfil ya esté activo. |

**Banderas de capacidad de núcleo** (`TUXCORERTD_COREFLAG_*`, sólo en `COREINFO`):

| Valor | Nombre | Significado |
|-------|--------|-------------|
| `0x0000` | `TUXCORERTD_COREFLAG_NONE` | Sin capacidades declaradas. |
| `0x0001` | `TUXCORERTD_COREFLAG_HOUSEKEEPING` | Nunca aislable (periféricos/IRQ; incluye el núcleo de CPU0). |
| `0x0002` | `TUXCORERTD_COREFLAG_ISOLATABLE` | Asignable a tiempo real (núcleo físico libre de *housekeeping*). |
| `0x0004` | `TUXCORERTD_COREFLAG_SMT` | Comparte núcleo físico con otros hilos lógicos (SMT). |

---

## 9. Broker de núcleos (v0.2)

`tuxcorertd` actúa como **broker** del conjunto de núcleos dedicables a tiempo real
(el *pool*). Su objetivo es que varias aplicaciones (libtuxwarp, `tuxrt`,
plugins, servicios de usuario) puedan **consultar los núcleos libres**, **pedir**
los que mejor encajen a su carga y, finalmente, **saber quién usa cada núcleo**,
con qué configuración y si está en uso. Por defecto **no se aísla nada**: el
pool existe, pero sólo se reserva cuando un cliente lo pide (lease).

### 9.1 Reglas del pool

- **Housekeeping (nunca dedicable):** el núcleo físico de **CPU0** (IRQ de
  teclado, ratón y periféricos → aislarlo puede colgar la entrada de usuario) y
  las CPUs que hoy tienen afinidad de IRQ de dispositivo.
- **Orden de reserva:** desde el **último núcleo hacia core1**, en **orden
  descendente** de índice. La reserva automática toma el núcleo físico libre de
  **mayor** índice y **todos** sus hermanos SMT.
- **Autoadaptación:** el número de núcleos del pool se adapta a la topología
  (hasta `--rt-cores N`; por defecto 2: uno para libtuxwarp/EtherCAT y otro para
  `tuxrt`).
- **SMT completo:** un núcleo se reserva con sus hilos hermanos, nunca un hilo
  suelto.
- **Coherencia:** una CPU **dentro** del pool nunca es `HOUSEKEEPING`; se
  clasifica `USED` (con dueño) o `FREE`. `HOUSEKEEPING` se reserva a las CPUs
  **fuera** del pool. Así `QUERY` y `COREINFO` son consistentes entre sí.

### 9.2 `ACQUIRE` — nombre de aplicación y reserva

Petición:

- `text` = **nombre de aplicación** (dueño del lease), máx. `TUXCORERTD_APP_NAME_LEN`.
  Vacío o ausente ⇒ nombre genérico. Queda registrado en el *lease*.
- `profile`, `flags` como en §5/§8.
- `n_cpus`/`cpus[]` = CPUs explícitas del pool (vacío ⇒ reserva automática según
  §9.1). Si alguna CPU está **fuera del pool** o ya **reservada**, responde
  `TUXCORERTD_E_INVALID`; si no queda ningún núcleo libre, `TUXCORERTD_E_BUSY`.

Respuesta `RSP_OK` como en §10.2.

### 9.3 `QUERY` — núcleos libres

Petición sin campos. Respuesta `TUXCORERTD_RSP_CORES`:

| Campo | Contenido |
|-------|-----------|
| `n_cpus` | nº de núcleos **libres**. |
| `cpus[]` | índices de los núcleos libres, de **mayor a menor** (orden de reserva). |
| `state` | `tuxcorertd_state_t` agregado (igual que `STATUS`). |
| `profile` | perfil activo (`NONE` si `OFF`). |
| `seq` | nº de leases activos. |
| `text` | resumen legible, p. ej. `2 nucleos libres de 4 dedicables`. |

### 9.4 `COREINFO` — detalle de un núcleo

Petición: `cpus[0]` = índice de CPU y `n_cpus` = 1. Respuesta `TUXCORERTD_RSP_CORES`:

| Campo | Contenido |
|-------|-----------|
| `state` | `tuxcorertd_core_state_t` (§6.1). |
| `flags` | `TUXCORERTD_COREFLAG_*` (§8). |
| `profile` | perfil aplicado al núcleo (`NONE` si `FREE`). |
| `pid` | PID del proceso dueño (`0` si libre). |
| `session` | id de lease del dueño (`0` si libre). |
| `text` | **nombre de la aplicación** dueña (vacío si libre). |
| `cpus[0]` | índice de CPU consultado (eco). |
| `cpus[1]` | UID del dueño (`0` si libre). |
| `cpus[2]` | nº de hermanos SMT del núcleo (incluye la propia CPU). |
| `cpus[3..3+n-1]` | índices lógicos de los hermanos SMT. |
| `n_cpus` | tamaño válido del vector `cpus[]` (= `3 + hermanos SMT`). |

Un índice de CPU fuera de rango (≥ nº de CPUs en línea) ⇒
`TUXCORERTD_E_INVALID`.

### 9.5 Ejemplo de sesión

```
$ tuxcorertdctl query
estado      : OFF
perfil      : none
leases      : 0
libres      : 4 7,6,5,4
detalle     : 4 nucleos libres de 4 dedicables

$ tuxcorertdctl hold --app myapp &        # reserva automática (mayor índice libre)
$ tuxcorertdctl query
estado      : DEGRADED
perfil      : low-latency
leases      : 1
libres      : 2 5,4

$ tuxcorertdctl coreinfo 7
cpu         : 7
estado      : USED
flags       : isolatable smt
perfil      : low-latency
app         : myapp
dueno       : pid=415069 uid=1000 session=1
smt         : 2 6,7

$ tuxcorertdctl coreinfo 0
cpu         : 0
estado      : HOUSEKEEPING          # CPU0 nunca se dedica
flags       : housekeeping
```

Al terminar `myapp` (o tras `release`), el lease desaparece y —si era el
último— el kernel se restaura (§11).

---

## 10. Secuencias de transacción

Toda transacción sigue el patrón **1 petición → 1 respuesta**:

```
   cliente                                   daemon
      │  ── tuxcorertd_msg_t (cmd=ACQUIRE) ──▶     │
      │  ◀── tuxcorertd_msg_t (cmd=RSP_OK)   ──     │
```

### 10.1 `HELLO`

Petición con `cmd = HELLO`. Respuesta `RSP_OK` con `state` actual. Sirve para
verificar la versión antes de operar.

### 10.2 `ACQUIRE`

Petición: `profile` (1 o 2), `flags`, `n_cpus` y `cpus[]` (vacío ⇒ automático),
`text` = nombre de aplicación (§9.2).
Respuesta `RSP_OK` con:

- `session`: id del lease asignado (> 0).
- `profile`, `state`, `n_cpus`, `cpus[]`: estado agregado tras aplicar.
- `text`: detalle legible (p. ej. `cgroup=isolated irq=214 governor=performance …`).

Errores posibles: `TUXCORERTD_E_INVALID` (perfil inválido o CPUs fuera del pool),
`TUXCORERTD_E_BUSY` (tabla de leases llena o sin núcleos libres).

### 10.3 `RELEASE`

Petición con `cmd = RELEASE`. Elimina el lease de la conexión y responde `RSP_OK`
con el `state` resultante. Es **idempotente**: liberar sin lease previo es un
no-op aceptado.

### 10.4 `STATUS`

Respuesta `RSP_STATUS` con:

- `state`, `profile`, `n_cpus`, `cpus[]`.
- `seq`: se reutiliza como **número de leases activos**.
- `text`: resumen legible (p. ej. `kernel normal` o el detalle del backend).

### 10.5 `PING`

Respuesta `RSP_OK` sin más datos.

### 10.6 `SHUTDOWN`

Sólo si el UID del *peer* (obtenido del kernel) es `0`. El daemon responde
`RSP_OK`, **restaura** el kernel y termina. Si el *peer* no es root: `RSP_ERROR`
con `TUXCORERTD_E_PERM`.

### 10.7 `QUERY`

Petición sin campos; respuesta `TUXCORERTD_RSP_CORES` con los núcleos libres (§9.3).
No requiere privilegios: cualquier aplicación puede consultar el pool antes de
decidir qué configuración pedir.

### 10.8 `COREINFO`

Petición con `cpus[0]` = índice de CPU y `n_cpus` = 1; respuesta
`TUXCORERTD_RSP_CORES` con el detalle del núcleo (§9.4). Índice fuera de rango ⇒
`TUXCORERTD_E_INVALID`.

---
### 10.9 `AUDIT` — auditoría hardware (Mejora #5)

Petición sin campos. Respuesta `TUXCORERTD_RSP_AUDIT`:

| Campo | Contenido |
|-------|-----------|
| `state` | `tuxcorertd_state_t` agregado (OK/DEGRADED/OFF). |
| `profile` | perfil activo (`NONE` si `OFF`). |
| `n_cpus` | nº de elementos válidos. |
| `cpus[]` | índices de CPUs consultadas. |
| `text` | resumen legible, p. ej. `0 brechas SMI, pico 42`. |
| `seq` | nº de leases activos. |
| `profile` | perfil activo. |

La auditoría consta de dos componentes:
- **Cuenta SMI:** lee el registrador MSR 0x34 (`SMI_COUNT`) al activar el lease y compara contra el valor actual. Si el contador aumentó desde el baseline, se incrementa `g_smi_count_breaches`.
- **Monitoreo eBPF:** si las sondas eBPF están cargadas (tracepoints `sched:sched_switch` y `irq:irq_handler_entry` filtrados a `isolated_cpus`), el mapa atómico refleja en tiempo real si alguna tarea no autorizada o IRQ ha entrado en un núcleo aislado.

Errores posibles: `TUXCORERTD_E_NOTSUP` si el hardware no soporta las funciones de auditoría.

---
### 10.10 `DEEP` — aislamiento profundo (Mejora #4)

Petición sin campos. Respuesta `TUXCORERTD_RSP_DEEP`:

| Campo | Contenido |
|-------|-----------|
| `state` | `tuxcorertd_state_t` agregado. |
| `profile` | perfil activo. |
| `n_cpus` | número de CPUs con configuración aplicada. |
| `cpus[]` | índices de CPUs con perfil aplicado. |
| `text` | resumen legible de todas las mejoras activadas. |
| `seq` | número de leases activos. |

Los componentes de aislamiento profundo reportados son:
- **RT Throttling:** estado de `sched_rt_runtime_us` (valor actual vs. -1 forzado).
- **Workqueues:** máscara de CPUs a las que están restringidas las colas de trabajo del kernel.
- **Timer & Watchdog:** estado de `timer_migration` y `nmi_watchdog`.
- **P-States:** estado de `intel_pstate/no_turbo` (fijado a 1).
- **NIC Tuning:** estado de coalescencia rx y máscara IRQ por interfaz.

Errores posibles: `TUXCORERTD_E_NOTSUP` si algunas funciones no están disponibles en la plataforma.

---

## 11. Cierre y auto-restauración

No existe un comando «desconectar». El cliente simplemente **cierra el socket**.
El daemon lo detecta (`read()` = 0) y:

1. elimina el lease asociado a esa conexión;
2. ejecuta `reconcile()`; si ya no quedan leases, **restaura el kernel**.

Este mecanismo cubre también la **muerte anormal** del cliente (crash/SIGKILL),
garantizando que el sistema nunca quede con la configuración «pegada».

---

## 12. Helpers *inline* del protocolo

El encabezado ofrece utilidades sin estado ni asignación:

| Helper | Función |
|--------|---------|
| `tuxcorertd_msg_init(m, cmd)` | Inicializa un mensaje con los valores por defecto. |
| `tuxcorertd_msg_valid(m)` | Valida `magic`, `version` y `n_cpus ≤ MAX_CPUS`. |
| `tuxcorertd_msg_set_text(m, s)` | Copia texto garantizando terminación NUL y sin desbordar. |

---

## 13. Reglas de evolución del protocolo

1. **Añadir** un comando o campo ⇒ **incrementar** `TUXCORERTD_PROTO_VERSION` y
   actualizar **ambas** copias del encabezado (daemon y `libtuxwarp`).
2. **Nunca** reinterpretar el significado de un valor existente (perfiles,
   estados, errores): los consumidores antiguos seguirían compilando pero
   obtendrían semántica distinta.
3. **Mantener** el mensaje como POD de tamaño fijo. Si el tamaño cambia, todos
   los clientes deben recompilarse contra la nueva versión.
4. **Reutilizar** campos con semántica por `cmd` es válido (lo hizo v0.2 con
   `cpus[]`, `flags`, `pid`, `session` y `text`), pero cada reutilización debe
   quedar **documentada aquí** y respetar el tamaño del POD.

5. **Criterios de desempeño**:
   - El sistema debe detectar el entorno de ejecución (SO + arquitectura) en
     menos de 100 milisegundos (medido en host typical con `clock_gettime`).
   - El filtrado de comandos debe ser O(n) donde n es el número de comandos
     definidos ( típicamente < 20), por lo que el sobrecosto es negligible.
   - No deben mostrarse comandos incompatibles en ningún escenario (validado
     mediante pruebas unitarias en Linux x86_64, Linux ARM64, macOS x86_64,
     macOS ARM64).
   - La información de consulta debe ser precisa y completa: la respuesta
     `AVAILABLE_COMMANDS` debe listar exactamente los comandos disponibles
     para el entorno detectado, con nombres y descripciones consistentes.
   - El sistema debe funcionar sin errores en todas las configuraciones de
     hardware y sistema operativo objetivo (tested en las 4 plataformas:
     linux-x86_64, linux-arm64, apple-x86_64, apple-arm64).
   - La inicialización del detector y obtención de capabilities debe completarse
    dentro del límite de 100ms en hardware típico.

7. **Pruebas de estrés y validación de núcleos**:
   - El sistema debe probarse en configuraciones con distinto número de núcleos
     (2, 4, 8, 16 y núcleos mayores) para verificar que el core 0 nunca se vea
     afectado por las operaciones de aislamiento o asignación dedicada.
   - En cada configuración de núcleos, se deben validar los siguientes escenarios:
     a) Núcleo único (solo core 0): el sistema debe operar normalmente sin
        intentos de aislamiento, core 0 permanece disponible para servicios del SO.
     b) Dos núcleos (core 0 + core 1): core 0 debe permanecer sin aislar; core 1
        puede ser aislado y asignado para perfiles tuxrt/ethertux/ethercat.
     c) Cuatro núcleos o más: validar que el algoritmo de selección descendente
        asigne núcleos comenzando desde core 1, preservando core 0 para el SO.
     d) Números de core inválidos: el sistema debe rechazar cualquier operación
        que intente aislar o asignar core 0, retornando error explicito.
   - Se deben ejecutar pruebas de estrés prolongada (mínimo 30 minutos) en cada
     configuración de núcleos, monitoreando estabilidad de dispositivos de E/S
     (ratón, teclado, puertos de red) y latencia de las tareas de tiempo real.
   - Se deben generar reportes de compatibilidad documentando los resultados en
     cada configuración de hardware objetivo (linux-x86_64, linux-arm64,
     apple-x86_64, apple-arm64).

6. **Extensibilidad**: Para añadir soporte a nuevas arquitecturas y sistemas
   operativos en versiones futuras, basta con:
   - Añadir los valores correspondientes en los enum `os_id_t` y `arch_id_t`
     definidos en `tuxcorert.h`.
   - Ampliar la tabla `available_cmds` en el handler `CMD_AVAILABLE_COMMANDS`
     del daemon con los nuevos requisitos `requires_os` y `requires_arch`.
   - Actualizar la versión del protocolo (`TUXCORERTD_PROTO_VERSION`) y
     replicar los cambios en ambas copias (daemon y `libtuxwarp`).
