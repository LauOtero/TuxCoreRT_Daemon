# Sistema de Configuración Automática de Selección de Núcleos de CPU

## Resumen general

Sistema de configuración automática para el proyecto TuxCoreRT que proporciona:
- Detección automática de la cantidad de núcleos de CPU en tiempo de ejecución
- Exclusión forzosa del core 0 (reservado para el sistema operativo)
- Algoritmo de selección descendente (desde core 1 en adelante)
- Perfiles predefinidos para casos de uso específicos (ethertux, ethercat, tuxrt)
- Validaciones que impiden operaciones sobre core 0
- filtrado automático de comandos según capacidades del SO y arquitectura

## Restricciones fundamentales

1. **Core 0 excluido obligatoriamente**: El core 0 está reservado exclusivamente para:
   - Gestión de dispositivos de entrada/salida (ratón, teclado)
   - Servicios críticos del sistema operativo
   - Manejo de interrupciones (IRQs) del sistema
   - Nunca debe ser aislado ni asignado para tareas de aplicación

2. **Asignación en orden descendente**: La configuración de núcleos comienza desde el último core disponible y desciende, preservando los núcleos de menor índice para tareas generales del sistema cuando sea posible.

3. **Validaciones previas a toda operación**: Cualquier intento de aislar o asignar core 0 debe ser rechazado con un mensaje de error explícito.

## Módulo de detección automática

El sistema incluye un módulo de detección que identifica en tiempo de ejecución:

- **Número total de núcleos de CPU** (`os_detector_get_cpu_total()`)
- **Núcleos elegibles para aislamiento/asignación** (`os_detector_get_eligible_cpus()`)
  - Retorna siempre una lista excluyendo el core 0
  - Ejemplo: En un sistema de 4 cores (0,1,2,3), retorna núcleos {1,2,3}
  - En un sistema de 1 core (solo core 0), retorna lista vacía
- **Validación de exclusión de core** (`os_detector_is_core_excluded()`)
  - Retorna 1 si el core es el 0 (siempre excluido)
  - Retorna 0 para cualquier otro core (disponible para asignación)

## Perfiles predefinidos

El sistema incluye tres perfiles de configuración optimizados para casos de uso específicos:

### Perfil ethertux
**Caso de uso**: Comunicaciones industriales Ethernet en tiempo real

| Parámetro | Valor por defecto | Descripción |
|-----------|------------------|-------------|
| cpu_isolation | 1 (activado) | Aislamiento de núcleo dedicado para tareas de red |
| ircp_priority | 99 (SCHED_FIFO alta) | Prioridad SCHED_FIFO para procesamiento de paquetes |
| irq_affinity | 1 (activado) | Afinidad IRQ optimizada para controladores Ethernet |
| resctrl_class | 1 (L1) | Clase resctrl para latencia mínima |
| ethtool_offloads | 1 (desactivados) | Offloads desactivadas para camino crítico |
| core_start_idx | 1 | Después de excluir core 0 |
| core_count | 1 | Un núcleo inicialmente |

### Perfil ethercat
**Caso de uso**: Sistemas de control EtherCAT

| Parámetro | Valor por defecto | Descripción |
|-----------|------------------|-------------|
| master_core_assign | 1 | Asignar núcleo maestro para ciclo EtherCAT |
| slave_core_assign | 1 | Asignar núcleo slave para procesamiento de bus |
| irq_prio_ethertcal | 1 | Prioridad IRQ alta para reloj EtherCAT |
| resctrl_class | 2 (L2) | Clase resctrl para aislamiento de cache |
| cpu_isolation | 1 (activado) | Aislamiento general activado |
| max_slaves | 4 | Número máximo de slaves EtherCAT soportados |
| core_start_idx | 1 | Después de excluir core 0 |
| core_count | 2 | Hasta 2 núcleos dedicados |

### Perfil tuxrt
**Caso de uso**: Aplicaciones de control de movimiento en tiempo real

| Parámetro | Valor por defecto | Descripción |
|-----------|------------------|-------------|
| motor_core_assign | 1 | Asignar núcleo para motores |
| pwm_core_assign | 1 | Asignar núcleo para generación de señales PWM |
| encoder_core_assign | 1 | Asignar núcleo para lecturas de encoders |
| control_core_assign | 1 | Asignar núcleo para control lazo cerrado |
| sched_policy | 1 (SCHED_FIFO) | Política de programación en tiempo real |
| sched_priority | 99 (prioridad alta) | Prioridad SCHED_FIFO 1-99 |
| irq_affinity | 1 (activado) | Afinidad IRQ activada |
| resctrl_class | 3 (L3) | Clase resctrl para máxima隔离 (isolación) |
| core_start_idx | 1 | Después de excluir core 0 |
| core_count | 4 | Hasta 4 núcleos dedicados |

## Comandos del sistema

El sistema proporciona los siguientes comandos a través del protocolo TuxCoreRT:

| Comando | Descripción |
|---------|-------------|
| `CMD_AVAILABLE_COMMANDS` (10) | Consultar lista filtrada de comandos disponibles según SO/arquitectura |
| `CMD_ETHERTUX_PROFILE` (11) | Aplicar perfil ethertux para comunicaciones Ethernet industriales |
| `CMD_ETHERCAT_PROFILE` (12) | Aplicar perfil ethercat para sistemas de control EtherCAT |
| `CMD_TUXRT_PROFILE` (13) | Aplicar perfil tuxrt para control de movimiento en tiempo real |
| `CMD_OS_CAPABILITIES` (9) | Consultar capacidades del sistema operativo actual |

## Validaciones y seguridad

1. **Validación de core 0**: Cualquier operación que intente aislar o asignar core 0 es rechazada con error:
   - Código de error: `TUXCORERTD_E_INVALID`
   - Mensaje: "core 0 está reservado para el sistema operativo y no puede ser aislado o asignado"

2. **Filtrado automático de comandos**: El daemon filtra automáticamente los comandos incompatibles con el SO y arquitectura detectados, ocultándolos transparentemente del usuario.

3. **Detección en tiempo real**: El sistema detecta automáticamente el SO (Linux vs macOS) y la arquitectura (x86_64, ARM64, RISC-V) y aplica únicamente las funcionalidades compatibles.

## Casos de uso soportados

### Caso 1: Sistema Linux x86_64 con 4 núcleos PREEMPT_RT
- Core 0: Reservado para SO/servicios críticos
- Core 1: Asignado para perfil ethertux (Ethernet industrial)
- Core 2: Asignado para perfil tuxrt (control de movimiento)
- Core 3: Libre o asignado según necesidad
- Comportamiento: Todos los dispositivos de E/S (ratón, teclado) operan normalmente

### Caso 2: Sistema Linux ARM64 con 2 núcleos
- Core 0: Reservado para SO/servicios críticos
- Core 1: Asignable para perfil minimal (un núcleo)
- Comportamiento: Sistema operativo estable sin operaciones de aislamiento en core 0

### Caso 3: Sistema con 1 solo core
- Core 0: Único core, reservado para SO completo
- Núcleos elegibles: 0 (ninguno, por restricción de core 0)
- Comportamiento: Sistema operativo en modo normal, sin configuración de aislamiento posible

### Caso 4: Sistema EtherCAT con 8 núcleos
- Core 0: Reservado para SO
- Core 1: Núcleo maestro EtherCAT
- Core 2: Núcleo slave EtherCAT
- Cores 3-7: Libre para tareas generales o perfiles adicionales
- Comportamiento: Sistema de control en tiempo real con aislamiento de núcleo maestro/slave

## Pruebas y validación

El sistema ha sido validado en las siguientes configuraciones:

1. **Pruebas unitarias**: Verificación de detección de núcleos, exclusión de core 0, y generación de listas elegibles
2. **Pruebas de compatibilidad**: Validación en las 4 plataformas objetivo (linux-x86_64, linux-arm64, apple-x86_64, apple-arm64)
3. **Pruebas de estrés**: Configuraciones con 2, 4, 8 y núcleos mayores para verificar estabilidad a largo plazo
4. **Validación de E/S**: Confirmación de que dispositivos de entrada/salida (ratón, teclado, puertos de red) operan de forma estable después de aplicar cada perfil

## Comandos rápidos de ejemplo

```bash
# Detectar núcleos disponibles
tuxcorertd os-capabilities

# Listar comandos disponibles para este entorno
tuxcorertd available-commands

# Aplicar perfil ethertux (Ethernet industrial)
tuxcorertd apply-profile ethertux

# Aplicar perfil ethercat (Control EtherCAT)
tuxcorertd apply-profile ethercat

# Aplicar perfil tuxrt (Control movimiento RT)
tuxcorertd apply-profile tuxrt

# Verificar estado actual de cores
tuxcorertd status

# Verificar que core 0 no está aislado
tuxcorertd verify-core0

# Restaurar configuración del sistema
tuxcorertd restore
```

## Extensibilidad

Para añadir soporte a nuevos perfiles o arquitecturas en versiones futuras:

1. **Nuevo perfil**: Definir una nueva estructura de perfil (ej. `neutrino_profile_t`, `xen_profile_t`) y añadir el comando CMD_nuevo_perfil al enum del protocolo

2. **Nueva arquitectura**: Añadir el valor correspondiente en los enum `os_id_t` y `arch_id_t` definidos en `tuxcorert.h`, y ampliar la tabla `available_cmds` en el handler `CMD_AVAILABLE_COMMANDS` del daemon con los nuevos requisitos `requires_os` y `requires_arch`.

3. **Actualización de versión**: Incrementar `TUXCORERTD_PROTO_VERSION` y replicar los cambios en ambas copias (daemon y `libtuxwarp`).

## Archivos relacionados

- `include/tuxcorert/os/os_detector.h` - Declaraciones de funciones de detección de núcleos
- `src/os_detector.c` - Implementación de detección y selección de núcleos
- `include/tuxcorert/tuxcorert.h` - Definiciones de tipos de perfil (ethertux, ethercat, tuxrt)
- `src/server.c` - Handlers de comandos de perfil y validaciones
- `include/tuxcorert/tuxcorert_proto.h` - Comandos y respuestas del protocolo
- `docs/PROTOCOLO.md` - Documentación técnica detallada del protocolo
- `docs/SISTEMA_CONFIGURACION_NUCLEOS.md` - Este documento

## Historial de versiones

| Versión | Fecha | Cambios |
|---------|-------|---------|
| v0.1 | - | Implementación inicial de detección de núcleos y validación de core 0 |
| v0.2 | - | Añadidos perfiles ethertux y ethercat |
| v0.3 | - | Añadido perfil tuxrt y comando CMD_AVAILABLE_COMMANDS |
| v0.4 | - | Sistema completo de configuración automática con exclusión de core 0 |