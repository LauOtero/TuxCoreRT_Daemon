# TuxCoreRT — Daemon de configuración dinámica de máximo rendimiento

**Aislamiento de núcleos y ajuste del kernel en caliente para libtuxwarp · Linux / macOS · todas las arquitecturas**

`TuxCoreRT` es un **daemon de configuración dinámica** que pone el sistema al
**máximo rendimiento** para las cargas de `libtuxwarp` (red determinista
EtherCAT/EtherTux) y, cuando ya no hace falta, **devuelve el kernel a su
funcionamiento normal**, sin editar nunca el gestor de arranque y sin reiniciar.

Aplica, según la plataforma y los privilegios disponibles:

- **aislamiento de núcleos** mediante *cgroup v2* `cpuset` (partición `isolated`);
- **afinidad de IRQ** (`/proc/irq/N/smp_affinity`) fuera de los núcleos aislados;
- ***governor*** de CPU (`performance`) y bloqueo de **C-states** (`/dev/cpu_dma_latency`);
- **Transparent Huge Pages** (`madvise`/`never`) y **mlock** para evitar *page faults*;
- en **macOS/XNU**, donde no existe aislamiento global de núcleos, **degrada de
  forma documentada** (la política Mach de tiempo real la aplica el cliente).

> **Filosofía rectora:** la configuración es **dinámica y reversible**. No se
> toca `/boot`; todo se aplica en caliente y **se restaura automáticamente**
> cuando el último proceso que la pidió termina (ver *Modelo de leases*).

---

## Modelo de leases y auto-restauración

El corazón del diseño es que **la configuración vive mientras exista al menos un
cliente que la haya pedido**. Cada petición crea un **lease** ligado a la conexión
con el daemon:

1. Un proceso llama a `tuxcorertd_acquire()` (o al atajo de libtuxwarp
   `tuxwarp_tuxcorertd_max_performance()`); el daemon aplica el perfil y mantiene la
   configuración.
2. Pueden coexistir **varios** leases (de distintos procesos). La configuración
   agregada es la **unión** de sus CPUs y el **perfil dominante**.
3. Cuando un cliente libera su lease explícitamente (`release`) o **se
   desconecta** —incluida la **muerte anormal** (crash/SIGKILL)—, el daemon lo
   detecta por el cierre del socket.
4. Cuando **el último** lease desaparece, el daemon **restaura el kernel** a su
   estado normal.

Por eso `tuxcorertdctl` no tiene una orden «on» que «quede puesta»: sería un lease
huérfano. En su lugar ofrece `run` (activa mientras corre un comando) y `hold`
(activa y espera).

---

## Broker de núcleos (pool dedicable)

`tuxcorertd` actúa además como **broker** del conjunto de núcleos dedicables a
tiempo real. Cualquier aplicación (libtuxwarp, `tuxrt`, plugins, servicios)
puede, **sin privilegios**, consultar qué núcleos hay libres y qué
características tiene cada uno antes de pedir su configuración.

- **Por defecto no se aísla nada.** El *pool* es un catálogo; la configuración
  real sólo se activa cuando un cliente crea un lease.
- **Reserva desde el último núcleo hacia core1**, en orden descendente, y
  **nunca** el núcleo de CPU0 (IRQ de teclado/ratón/periféricos) ni las CPUs con
  IRQ de dispositivo. El pool se **adapta** al nº de cores (`--rt-cores N`).
- **Núcleos físicos completos**: se reserva el núcleo y todos sus hermanos SMT.
- **Dueño registrado**: cada lease guarda PID, UID y el **nombre de aplicación**
  (`--app NOMBRE`), de modo que siempre se sabe *quién* usa cada núcleo, con qué
  perfil y si está en uso.

Consulta:

```bash
tuxcorertdctl query              # núcleos libres, en orden de reserva
tuxcorertdctl coreinfo 7         # detalle: estado, dueño (PID/UID/app), perfil, SMT
tuxcorertdctl hold --app myapp   # reserva automática; registra "myapp" como dueño
```

`coreinfo` reporta por núcleo `FREE` (libre), `USED` (reservado, con dueño) o
`HOUSEKEEPING` (nunca aislable; incluye el núcleo de CPU0). La clasificación es
coherente con la lista de `query`.

---

## Componentes

| Artefacto | Tipo | Descripción |
|-----------|------|-------------|
| `libtuxcorertd` | biblioteca compartida (C-ABI) | Cliente de control: hablar con el daemon desde cualquier proceso. Autocontenida (solo `libc`). |
| `tuxcorertd` | ejecutable | El daemon. Escucha en un *Unix domain socket* y aplica/revierte la configuración. |
| `tuxcorertdctl` | ejecutable | Herramienta de línea de órdenes para operar el daemon. |

La biblioteca `libtuxwarp` integra este mismo protocolo de forma **autocontenida**
(no enlaza con `libtuxrtd`) mediante su módulo `platform/tuxcorertd_client`
(ver *Integración con libtuxwarp*).

---

## Plataformas y arquitecturas

| Plataforma | Arquitecturas | Backend | Comportamiento |
|------------|---------------|---------|----------------|
| Linux | `x86_64`, `arm64`/`aarch64`, `riscv64` | `backend_linux.c` | Aislamiento cgroup v2 + IRQ + governor + C-states + THP |
| macOS (XNU) | `apple-arm64`, `apple-x86_64` | `backend_macos.c` | **DEGRADED**: la política RT Mach (`THREAD_TIME_CONSTRAINT_POLICY`) la aplica el cliente |

El backend se selecciona **en tiempo de compilación** (`if(APPLE)` en CMake).
Ambos exponen el mismo contrato (`tuxcorertd_backend_apply` / `tuxcorertd_backend_restore`).

---

## Requisitos

- **Compilación:** CMake ≥ 3.16, un compilador C11 (GCC/Clang), Ninja o Make.
  Sin dependencias de terceros (solo `libc`).
- **Ejecución (Linux):** un *init* con `systemd` (recomendado) y capacidades
  `CAP_SYS_ADMIN CAP_SYS_NICE CAP_IPC_LOCK CAP_NET_ADMIN`, o `root`. Sin
  privilegios, el daemon degrada y lo reporta como `DEGRADED`.

---

## Compilación

```bash
# Configuración y build nativo
cmake -S . -B build/linux-x86_64 -DCMAKE_BUILD_TYPE=Release -G Ninja
cmake --build build/linux-x86_64 --parallel

# Suite de tests
ctest --test-dir build/linux-x86_64 --output-on-failure
```

### Multi-arquitectura

`build-all.sh` orquesta las cinco variantes (`linux-x86_64`, `linux-arm64`,
`linux-riscv64`, `apple-x86_64`, `apple-arm64`) usando los toolchains de
`cmake/toolchain/`:

```bash
./build-all.sh --list              # muestra las arquitecturas disponibles
./build-all.sh --arch=linux-arm64  # construye una variante
./build-all.sh --all               # intenta todas (requiere toolchains)
```

Los binarios se instalan por arquitectura en `dist/<arch>/`. Los tests solo se
ejecutan en la build **nativa** (los binarios *cross* no son ejecutables).

---

## Instalación

```bash
cmake --install build/linux-x86_64 --prefix /usr/local
```

Instala: `libtuxcorertd.so` en `lib/`, `tuxcorertd` en `sbin/`, `tuxcorertdctl` en `bin/`,
las cabeceras en `include/tuxcorert/` y el módulo CMake `find_package(TuxCoreRT)`.

### Servicio (Linux / systemd)

```bash
sudo install -m 0644 systemd/tuxcorertd.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now tuxcorertd
```

El servicio arranca el daemon con las *capabilities* mínimas
(`AmbientCapabilities=`), **sin `root` completo**.

### Servicio (macOS / launchd)

```bash
sudo cp launchd/com.tuxedort.tuxcorertd.plist /Library/LaunchDaemons/
sudo launchctl load -w /Library/LaunchDaemons/com.tuxedort.tuxcorertd.plist
```

---

## Uso rápido

```bash
# Estado agregado del daemon
tuxcorertdctl status

# Broker: núcleos libres y detalle de uno concreto
tuxcorertdctl query
tuxcorertdctl coreinfo 7

# Activar máxima latencia mientras corre tu aplicación; al terminar, el
# kernel vuelve a la normalidad automáticamente. --app registra el dueño.
tuxcorertdctl run --profile low-latency --app mi_gateway --cpus 4-7 -- ./mi_gateway

# Activar y mantener hasta Ctrl-C
tuxcorertdctl hold --profile throughput

# Restaurar y detener el daemon (requiere privilegios)
sudo tuxcorertdctl shutdown
```

### Opciones del daemon

```
tuxcorertd [--socket RUTA] [--foreground] [--verbose N] [--profile P]
       [--rt-cores N] [--idle-timeout S] [--version] [--help]
```

- `--socket RUTA` — ruta del socket de control (def. `/run/tuxcorertd.sock`).
- `--foreground` — no daemonizar (para `systemd`/`launchd`).
- `--verbose N` — 0=error 1=warn 2=info 3=debug (def. 2).
- `--profile P` — perfil por defecto: `low-latency` | `throughput`.
- `--rt-cores N` — tamaño del pool dedicable (núcleos físicos; def. 2: uno para
  libtuxwarp/EtherCAT y otro para el daemon de control `tuxrt`). El daemon se
  adapta al nº de cores del procesador y **nunca** aísla el núcleo de
  periféricos (CPU0) ni las CPUs con IRQ de dispositivo. El pool es sólo un
  **catálogo**: por defecto **no se aísla nada** hasta que un cliente lo pide.
- `--idle-timeout S` — salir tras S segundos sin clientes (0 = nunca).

---

## Integración con libtuxwarp

`libtuxwarp` es **autocontenida**: replica el protocolo en
`include/platform/tuxcorertd_proto.h` y habla con el daemon sin enlazar `libtuxrtd`.
El módulo público es `platform/tuxcorertd_client.h`:

```c
#include <libtuxwarp/libtuxwarp.h>   /* incluye platform/tuxcorertd_client.h */

tuxwarp_tuxcorertd_t rt;
tuxwarp_tuxcorertd_init(&rt);

/* Pedir al daemon la configuración de máximo rendimiento (perfil de mínima
 * latencia, CPUs automáticas). Crea un lease. */
if (tuxwarp_tuxcorertd_connect(&rt, NULL) == SUCCESS) {
    (void)tuxwarp_tuxcorertd_max_performance(&rt);
}

/* ... ejecutar la carga de tiempo real ... */

/* Devolver el kernel a su funcionamiento normal: libera el lease; si era el
 * último, el daemon restaura el sistema. */
(void)tuxwarp_tuxcorertd_restore_kernel(&rt);
tuxwarp_tuxcorertd_disconnect(&rt);
```

API completa (en `include/platform/tuxcorertd_client.h`):

| Función | Propósito |
|---------|-----------|
| `tuxwarp_tuxcorertd_available()` | ¿Hay un daemon escuchando? |
| `tuxwarp_tuxcorertd_connect()` | Conecta (ruta explícita o la primera disponible). |
| `tuxwarp_tuxcorertd_max_performance()` | **Pide máximo rendimiento** (perfil LOW_LATENCY, CPUs auto). |
| `tuxwarp_tuxcorertd_acquire()` | Pide un perfil/CPU concretos; incluye el **nombre de aplicación**. |
| `tuxwarp_tuxcorertd_query()` | **Núcleos libres** del pool (broker), en orden de reserva. |
| `tuxwarp_tuxcorertd_core_info()` | **Detalle de un núcleo**: uso, dueño (PID/UID/app), perfil, SMT. |
| `tuxwarp_tuxcorertd_restore_kernel()` | **Devuelve el kernel a la normalidad** (libera el lease). |
| `tuxwarp_tuxcorertd_status()` | Instantánea del estado agregado. |
| `tuxwarp_tuxcorertd_disconnect()` | Cierra la conexión (el daemon libera el lease). |

Si el daemon no está presente o faltan privilegios, las funciones devuelven un
`status_t` negativo y la aplicación puede **degradar** (p. ej. seguir con
`SCHED_OTHER` y afinidad simple).

---

## Perfiles y estados

| Perfil | Efecto |
|--------|--------|
| `TUXCORERTD_PROFILE_LOW_LATENCY` | cpuset aislado + IRQ + governor + C-states + THP + mlock |
| `TUXCORERTD_PROFILE_THROUGHPUT` | cpuset aislado + IRQ, sin forzar latencia |

| Estado | Significado |
|--------|-------------|
| `TUXCORERTD_STATE_OFF` | sin configuración activa (kernel normal) |
| `TUXCORERTD_STATE_OK` | aplicada en su máximo disponible |
| `TUXCORERTD_STATE_DEGRADED` | aplicada parcialmente (faltan permisos/features) |

La **matriz de degradación** completa (qué se pierde y por qué en cada caso)
está en [`docs/CONFIGURACION_RENDIMIENTO.md`](docs/CONFIGURACION_RENDIMIENTO.md),
el documento rector del ecosistema.

---

## Documentación

- [`docs/ARQUITECTURA.md`](docs/ARQUITECTURA.md) — diseño interno: módulos, leases, `reconcile()`, backends, determinismo.
- [`docs/PROTOCOLO.md`](docs/PROTOCOLO.md) — el protocolo binario cliente↔daemon.
- [`docs/CONFIGURACION_RENDIMIENTO.md`](docs/CONFIGURACION_RENDIMIENTO.md) — guía rectora de máximo rendimiento y degradación (cgroups, IRQ, governor, capacidades, paquetes por distribución).

---

## Estructura del repositorio

```
TuxCoreRT/
├── CMakeLists.txt          # build, instalación, tests, CPack
├── build-all.sh            # orquestación multi-arquitectura
├── cmake/toolchain/        # toolchains cross (arm64, riscv64, apple-*)
├── include/tuxcorert/         # API pública: tuxcorert.h, tuxcorertd_proto.h, log.h
├── src/
│   ├── daemon_main.c       # punto de entrada del daemon
│   ├── server.c/.h         # bucle poll(2), leases, auto-restauración
│   ├── registry.c/.h       # tabla de leases + agregación + dueño por núcleo
│   ├── profile.c/.h        # construcción del "plan" (política)
│   ├── discover.c/.h       # topología (CPUs, cgroup) — solo lectura
│   ├── backend_linux.c     # mecanismo Linux (cgroup/IRQ/governor/...)
│   ├── backend_macos.c     # mecanismo macOS (degrada documentadamente)
│   ├── client.c, io.c      # cliente (libtuxcorertd)
│   └── log.c               # logging estructurado
├── tools/tuxcorertdctl.c       # CLI de control
├── tests/                  # suite unitaria + integración
├── systemd/                # unidad de servicio Linux
├── launchd/                # plist de servicio macOS
└── docs/                   # documentación
```

---

## Tests

```bash
ctest --test-dir build/linux-x86_64 --output-on-failure
```

Cubren: contrato del protocolo (ABI fija), registro y agregación de leases
(incluido el dueño por núcleo), construcción del plan, descubrimiento de
topología, el **broker** (`query`/`coreinfo`) e **integración cliente↔daemon**
(incluida la **auto-restauración tras la muerte anormal del cliente**). El test
de integración no requiere privilegios: el backend degrada.

---

## Licencia

MIT (ecosistema TuxedoRT).
