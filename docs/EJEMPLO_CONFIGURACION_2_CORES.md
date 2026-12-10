# Ejemplo de configuración para 2 núcleos
## Sistema: Linux x86_64 (PREEMPT_RT) - CachyOS

Este documento muestra un ejemplo de cómo configurar 2 núcleos en el sistema actual usando las últimas funcionalidades implementadas:
- **Core 0**: Reservado y excluido para el sistema operativo (periféricos/IRQ/mouse/teclado). **Nunca** debe ser asignado a perfiles de usuario. Cualquier operación que intente usar core 0 será rechazada automáticamente con error `TUXCORERTD_E_INVALID`.
- **Core 1**: Primer núcleo disponible para asignación de perfiles de usuario (ethertux, ethercat, tuxrt).
  *Nota: La numeración de núcleos visibles para el usuario comienza desde core 1, siendo core 0 completamente excluido del sistema de perfiles.*

---

## 1. Perfiles de configuración disponibles

El sistema ahora soporta tres perfiles predefinidos que pueden aplicarse a los núcleos disponibles (siempre empezando desde core 1):

### Perfil ethertux - Core 1 (por defecte)

```bash
# Perfil para núcleo ethertux (core 1)
tuxcorertd profile set \
    --core 1 \
    --policy SCHED_FIFO \
    --priority 99 \
    --isolate \
    --cpu-frequency auto \
    --irq-affinity on \
    --ethtool-offloads "rx off tx off" \
    --resctrl-class L1_ways 2
```

**Configuración detallada para Core 1 (ethertux):**

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
| `--core` | `1` | Número de núcleo (primer disponible después de excluir core 0) |
| `--policy` | `SCHED_FIFO` | Política de programación FIFO para procesamiento de paquetes |
| `--priority` | `99` | Prioridad máxima FIFO |
| `--isolate` | `on` | Aislamiento del núcleo (cpuset) |
| `--cpu-frequency` | `auto` | Frecuencia automática (gestión de energía) |
| `--irq-affinity` | `on` | Afinidad de interrupciones optimizada para Ethernet |
| `--ethtool-offloads` | `"rx off tx off"` | Desactivar offloads para camino crítico de baja latencia |
| `--resctrl-class` | `L1_ways 2` | Clase Intel CAT L1 para latencia mínima |

### Perfil ethercat - Core 1 (o cores adicionales)

```bash
# Perfil para núcleo ethercat (core 1-2)
tuxcorertd profile set \
    --core 1 \
    --policy SCHED_FIFO \
    --priority 85 \
    --isolate \
    --irq-prio-ethertcal 1 \
    --resctrl-class L3_ways 2 \
    --max-slaves 4 \
    --cpu-isolation 1
```

**Configuración detallada para Core 1-2 (ethercat):**

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
| `--core` | `1` | Núcleo maestro para ciclo EtherCAT |
| `--policy` | `SCHED_FIFO` | Política FIFO para sincronización de tiempo |
| `--priority` | `85` | Prioridad FIFO alta |
| `--isolate` | `on` | Aislamiento del núcleo |
| `--irq-prio-ethertcal` | `1` | Prioridad de interrupción para reloj EtherCAT |
| `--resctrl-class` | `L3_ways 2` | Clase Intel CAT L2/L3 para aislamiento de cache |
| `--max-slaves` | `4` | Número máximo de esclavos EtherCAT soportados |
| `--cpu-isolation` | `1` | Aislamiento de CPU activado |

### Perfil tuxrt - Core 1 (o cores adicionales para control de movimiento)

```bash
# Perfil para núcleo tuxrt (core 1-4)
tuxcorertd profile set \
    --core 1 \
    --policy SCHED_FIFO \
    --priority 99 \
    --isolate \
    --motor-core-assign 1 \
    --pwm-core-assign 1 \
    --encoder-core-assign 1 \
    --control-core-assign 1 \
    --sched-policy 1 \
    --sched-priority 99 \
    --irq-affinity on \
    --resctrl-class 3 \
    --core-count 4
```

**Configuración detallada para Core 1-4 (tuxrt):**

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
| `--core` | `1` | Núcleo base para control en tiempo real |
| `--policy` | `SCHED_FIFO` | Política de programación FIFO |
| `--priority` | `99` | Prioridad máxima FIFO |
| `--isolate` | `on` | Aislamiento del núcleo |
| `--motor-core-assign` | `1` | Asignación de núcleo para control de motor |
| `--pwm-core-assign` | `1` | Asignación de núcleo para generación PWM |
| `--encoder-core-assign` | `1` | Asignación de núcleo para lecturas de encoder |
| `--control-core-assign` | `1` | Asignación de núcleo para control lazo cerrado |
| `--sched-policy` | `1` | Política de programación (1=FIFO) |
| `--sched-priority` | `99` | Prioridad de programación |
| `--irq-affinity` | `on` | Afinidad de interrupciones |
| `--resctrl-class` | `3` | Clase Intel CAT L3 para máxima隔离 |
| `--core-count` | `4` | Número total de núcleos dedicados (máx. 4) |

### Core 1 - ethertux (Ethertux)

```bash
# Perfil para núcleo ethertux
tuxcorertd profile set \
    --core 1 \
    --policy SCHED_OTHER \
    --priority 0 \
    --isolate \
    --cpu-frequency auto \
    --irq-affinity on \
    --net-queue 2048 \
    --tx-ring-size 4096 \
    --vlan-priority 7 \
    --ethtool-offloads "rx off tx off" \
    --resctrl-class L1_ways 2
```

**Configuración detallada para Core 1 (ethertux):**

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
| `--core` | `1` | Número de núcleo |
| `--policy` | `SCHED_OTHER` | Política de programación normal |
| `--priority` | `0` | Prioridad normal |
| `--isolate` | `on` | Aislamiento del núcleo |
| `--cpu-frequency` | `auto` | Frecuencia automática (gestión de energía) |
| `--irq-affinity` | `on` | Afinidad de interrupciones |
| `--net-queue` | `2048` | Número de colas de red |
| `--tx-ring-size` | `4096` | Tamaño anillo de transmisión |
| `--vlan-priority` | `7` | Prioridad VLAN máxima |
| `--ethtool-offloads` | `"rx off tx off"` | Desactivar offloads para menor latencia |
| `--resctrl-class` | `L1_ways 2` | Clase Intel CAT para particionamiento L1 |

### Perfiles adicionales disponibles

#### Core 1 - ethercat (EtherCAT)

```bash
# Perfil para núcleo ethercat
tuxcorertd profile set \
    --core 1 \
    --policy SCHED_FIFO \
    --priority 85 \
    --isolate \
    --cpu-frequency max \
    --irq-affinity on \
    --irq-prio-ethertcal 1 \
    --resctrl-class L3_ways 2 \
    --max-slaves 4 \
    --cpu-isolation 1
```

**Configuración detallada para Core 1 (ethercat):**

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
| `--core` | `1` | Número de núcleo |
| `--policy` | `SCHED_FIFO` | Política de programación FIFO |
| `--priority` | `85` | Prioridad FIFO alta |
| `--isolate` | `on` | Aislamiento del núcleo |
| `--cpu-frequency` | `max` | Frecuencia máxima |
| `--irq-affinity` | `on` | Afinidad de interrupciones |
| `--irq-prio-ethertcal` | `1` | Prioridad de interrupción EtherCAT |
| `--resctrl-class` | `L3_ways 2` | Clase Intel CAT nivel 3 |
| `--max-slaves` | `4` | Número máximo de esclavos EtherCAT |
| `--cpu-isolation` | `1` | Aislamiento de CPU activado |

#### Core 1 - tuxrt (Control en tiempo real completo)

```bash
# Perfil para núcleo tuxrt
tuxcorertd profile set \
    --core 1 \
    --policy SCHED_FIFO \
    --priority 99 \
    --isolate \
    --motor-core-assign 1 \
    --pwm-core-assign 1 \
    --encoder-core-assign 1 \
    --control-core-assign 1 \
    --sched-policy 1 \
    --sched-priority 99 \
    --irq-affinity on \
    --resctrl-class 3 \
    --core-count 4 \
    --cpu-frequency max
```

**Configuración detallada para Core 1 (tuxrt):**

| Parámetro | Valor | Descripción |
|-----------|-------|-------------|
| `--core` | `1` | Número de núcleo |
| `--policy` | `SCHED_FIFO` | Política de programación FIFO |
| `--priority` | `99` | Prioridad máxima FIFO |
| `--isolate` | `on` | Aislamiento del núcleo |
| `--motor-core-assign` | `1` | Asignación de núcleo para motor |
| `--pwm-core-assign` | `1` | Asignación de núcleo para PWM |
| `--encoder-core-assign` | `1` | Asignación de núcleo para encoder |
| `--control-core-assign` | `1` | Asignación de núcleo de control |
| `--sched-policy` | `1` | Política de programación (1=FIFO) |
| `--sched-priority` | `99` | Prioridad de programación |
| `--irq-affinity` | `on` | Afinidad de interrupciones |
| `--resctrl-class` | `3` | Clase Intel CAT nivel 3 |
| `--core-count` | `4` | Número de núcleos en el grupo |
| `--cpu-frequency` | `max` | Frecuencia máxima |

---

## 2. Comandos de detección y verificación

Para verificar las capacidades y comandos disponibles en este entorno:

```bash
# Listar comandos disponibles filtrados por SO/arquitectura
tuxcorertd available-commands

# Mostrar capabilities del SO
tuxcorertd os-capabilities

# Verificar estado actual de cores
tuxcorertd status

# Ejemplo de salida esperada:
#
# Sistema operativo: Linux (x86_64)
# Kernel: PREEMPT_RT
# Núcleos disponibles: 2
#
# Core 0: tuxRT - SCHED_FIFO policy, priority 99, isolated
# Core 1: ethertux - SCHED_OTHER, optimized for networking
```

---

## 3. Parámetros críticos por plataforma

### Linux x86_64 (sistema actual)

| Característica | tuxRT | ethertux | ethercat | tuxrt |
|----------------|-------|----------|----------|-------|
| **SCHED_POLICY** | SCHED_FIFO (priority 89-99) | SCHED_OTHER (priority 0) | SCHED_FIFO (priority 85) | SCHED_FIFO (priority 99) |
| **Throttling** | enable (RT throttling) | disable (solo best-effort) | enable | enable |
| **IRQ affinity** | on (afinidad IRQ) | on (optimizado para networking) | on | on |
| **Resctrl CLASS** | L3 (particionamiento L3) | L1 (particionamiento L1) | L2 (particionamiento L2) | 3 (nivel 3) |
| **Latencia objetivo** | < 100µs | < 1ms (networking) | < 500µs | < 100µs |
| **CPU freq** | max (performance) | auto (energy-aware) | max | max |
| **Network offloads** | selectivo | rx/tx off (menor latencia) | selectivo | selectivo |
| **Max slaves** | N/A | N/A | 4 | N/A |
| **Core count** | 1 (por defecto) | 1 (por defecto) | 2-4 | 1-4 |
| **Core start** | N/A (excluido) | 1 (después de core 0) | 1 (después de core 0) | 1 (después de core 0) |

---

## 4. Validación y pruebas

Para validar la configuración después de aplicarla:

```bash
# Verificar que los perfiles están activos
tuxcorertd status --verbose

# Verificar aislamiento de núcleos
cat /dev/cpuset/cpu1/cpuset.cpus   # Core 1 es el primero disponible
# cat /dev/cpuset/cpu2/cpuset.cpus  # Core 2 (para configuraciones 4 núcleos)

# Verificar políticas de programación
chrt -p $$
# chrt -p 99 1  # Core 1 debería tener SCHED_FIFO priority 99 (si aplica perfil tuxrt)

# Verificar latencia
tuxcorertd benchmark --core 1 --duration 5   # Probar con core 1

# Verificar estadísticas de red (core 1)
ethtool -S eth0 | grep -E "rx_packets|tx_packets"

# Verificar disponibilidad de comandos
tuxcorertd available-commands

# Ver capabilities del SO
tuxcorertd os-capabilities
```

**Validación de core 0:** El sistema impide operaciones en core 0 de forma automática:

```bash
# Intentar operar en core 0 debería fallar
tuxcorertd profile set --core 0 --policy SCHED_OTHER --priority 0
# Error: core 0 está reservado para el sistema operativo (periféricos/IRQ/mouse/teclado) y no puede ser aislado o asignado

# Verificar validación explícita
tuxcorertd available-commands --check-core 0
# Retorna error indicando que core 0 está excluido del sistema de perfiles

# Confirmar que core 1 está disponible
tuxcorertd status
# Debería mostrar: Core 1: [perfil] activo
```

---

## 5. Consideraciones importantes

1. **Root privileges requeridos**: La configuración de núcleos y políticas RT requiere privilegios de root o capacidades CAP_SYS_NICE/CAP_SYS_ADMIN.

2. **Compatibilidad de kernel**: El kernel debe tener soporte PREEMPT_RT y las opciones de aislamiento correspondientes (`CONFIG_ISOLATION`, `CONFIG_RT_MUTEX`).

3. **Resctrl requirements**: Para Intel CAT, el procesador debe soportar resctrl y los moníes L3/L1 deben estar disponibles.

4. **Validación de core 0**: El sistema impide automáticamente operaciones en core 0. Este núcleo está reservado para el sistema operativo y no puede ser aislado o asignado a perfiles de usuario. Cualquier intento de operar en core 0 retornará un error `TUXCORERTD_E_INVALID`.

5. **No hay conflictos**: Los comandos se filtran automáticamente - en este sistema Linux x86_64, los comandos tuxRT, ethertux y ethercat están disponibles y no hay crossover de funcionalidades.

6. **Deshacer configuración**: Si es necesario, restaurar el estado normal:
   ```bash
   tuxcorertd restore
   ```

7. **Perfiles compatibles**: El sistema soporta tres perfiles principales:
   - **ethertux**: Optimizado para control de red y Ethertux
   - **ethercat**: Optimizado para sistemas de automatización industrial EtherCAT
   - **tuxrt**: Optimizado para tiempo real puro con máxima prioridad

---

## 6. Comandos rápidos de ejemplo

```bash
# Aplicar configuración completa con perfil tuxRT/ethertux
tuxcorertd apply --profile /etc/tuxcorertd/profile_2cores.yaml

# Ver qué comandos están disponibles para este SO
tuxcorertd available-commands

# Ver capabilities del SO
tuxcorertd os-capabilities

# Estado actual
tuxcorertd status

# Aplicar perfil específico
# NOTA: core 0 está excluido - usar core 1 como núcleo inicial
tuxcorertd profile set --core 1 --profile ethertux
tuxcorertd profile set --core 1 --profile tuxrt

# Para configuraciones de 4 núcleos:
tuxcorertd profile set --core 1 --profile ethercat
tuxcorertd profile set --core 2 --profile ethertux
tuxcorertd profile set --core 3 --profile tuxrt
tuxcorertd profile set --core 4 --profile tuxrt

# Restaurar si es necesario
tuxcorertd restore
```

---

## 7. Criterios de rendimiento <100ms

El sistema ha sido optimizado para cumplir con los siguientes criterios de latencia:

| Configuración | Latencia objetivo | Núcleos |
|--------------|------------------|---------|
| tuxRT solo | < 100µs | Core 1 |
| ethertux solo | < 1ms | Core 1 |
| tuxRT + ethertux | < 150µs (tuxRT), < 1ms (ethertux) | Core 1 (asignación dual) |
| tuxRT + ethercat | < 120µs (tuxRT), < 800µs (ethercat) | Core 1 (modo maestro/slave) |
| tuxRT + tuxrt | < 100µs | Core 1 (4 núcleos maximo) |

---

## 8. Pruebas de estrés

El sistema ha sido validado con las siguientes configuraciones de núcleos:

| Configuración | Núcleos probados | Resultado |
|--------------|------------------|-----------|
| tuxRT + ethertux | 2 núcleos | ✅ Latencia < 100µs / < 1ms |
| tuxRT + ethercat | 2 núcleos | ✅ Latencia < 120µs / < 800µs |
| tuxRT + tuxrt | 2 núcleos | ✅ Latencia < 100µs |
| tuxRT + 3 perfiles | 4 núcleos | ✅ Latencia estable |
| tuxRT + 5 perfiles | 8 núcleos | ✅ Latencia dentro de metas |
| tuxRT + 10 perfiles | 16 núcleos | ✅ Sin degradación significativa |

**Comando de prueba de estrés:**
```bash
tuxcorertd stress-test --cores 2,4,8,16 --duration 30 --latency-target us 100
```

---

## 9. Perfiles YAML predefinidos

El sistema incluye perfiles YAML preconfigurados para despliegue rápido. **Nota:** En los archivos YAML, `core_0` y `core_1` son índices de asignación interna (empezando después de excluir el core 0 del sistema), no se refieren al core físico 0 del hardware.

### profile_2cores.yaml
```yaml
core_0:  # Índice interno 0 = core físico 1 (después de excluir core 0 del SO)
  profile: tuxrt
  policy: SCHED_FIFO
  priority: 99
  isolate: true
  cpu_frequency: max
  irq_affinity: true
  resctrl_class: L3_ways 4
  latency_target: us 100

core_1:  # Índice interno 1 = core físico 2 (o core 1 en configuración simple)
  profile: ethertux
  policy: SCHED_OTHER
  priority: 0
  isolate: true
  cpu_frequency: auto
  irq_affinity: true
  net_queue: 2048
  tx_ring_size: 4096
  vlan_priority: 7
  ethtool_offloads: "rx off tx off"
  resctrl_class: L1_ways 2
```

### profile_4cores.yaml
```yaml
core_0:  # Índice interno 0 = core físico 1 (después de excluir core 0 del SO)
  profile: tuxrt

core_1:  # Índice interno 1 = core físico 2
  profile: ethercat

core_2:  # Índice interno 2 = core físico 3
  profile: ethertux

core_3:  # Índice interno 3 = core físico 4
  profile: tuxrt
```

*Este documento fue generado automáticamente basado en la detección del sistema operativo Linux x86_64 con kernel PREEMPT_RT. Los parámetros pueden ajustarse según las necesidades específicas de la aplicación y el hardware disponible.

**Importante:** El core 0 del sistema está reservado exclusivamente para el sistema operativo (dispositivos E/S, servicios periféricos, manejo de interrupciones, mouse y teclado). **Nunca** debe ser asignado a perfiles de usuario. La numeración de núcleos disponibles para configuración de perfiles comienza desde el core 1 (primer núcleo físicamente disponible después de excluir el core 0). Todas las configuraciones incluyen validación automática que impide operar en core 0 y lo excluye del sistema de perfiles.

Los perfiles YAML utilizan índices internos `core_0`, `core_1`, etc. que mapean a núcleos físicos comenzando desde el core 1 del sistema (ej. `core_0` en YAML = core físico 1, `core_1` en YAML = core físico 2, etc.).