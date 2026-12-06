#include "perfil.h"
#include "perfil_generado.h"
#include <string.h>
#include <stdio.h>

const char *perfilNombre(void)
{
    return KS_PERFIL;
}

void perfilInit(PerfilEstado *estado)
{
    if (!estado) return;
    memset(estado, 0, sizeof(*estado));
    estado->modeloValido = R_SUCCEEDED(APT_CheckNew3DS(&estado->esNew));
    const bool acelerar = estado->modeloValido && estado->esNew && KS_PERFIL_ACELERADO;
    /* libctru recuerda esta elección al despertar la consola... una cosa menos de qué preocuparnos. */
    osSetSpeedupEnable(acelerar);
    estado->resultadoCpu = ptmSysmInit();
    if (R_SUCCEEDED(estado->resultadoCpu)) {
        estado->resultadoCpu = PTMSYSM_ConfigureNew3DSCPU(acelerar ? 3 : 0);
        ptmSysmExit();
    }
    Handle limit = 0;
    if (R_SUCCEEDED(svcGetResourceLimit(&limit, CUR_PROCESS_HANDLE))) {
        ResourceLimitType type = RESLIMIT_COMMIT;
        s64 bytes = 0;
        estado->memoriaValida = R_SUCCEEDED(svcGetResourceLimitLimitValues(&bytes, limit, &type, 1)) &&
                               bytes > 0 && (u64)bytes <= UINT32_MAX;
        if (estado->memoriaValida) estado->memoriaLimiteBytes = (u32)bytes;
        svcCloseHandle(limit);
    }
}

bool perfilGuardarDiagnostico(const PerfilEstado *estado, const char *ruta)
{
    if (!estado || !ruta) return false;
    FILE *file = fopen(ruta, "wb");
    if (!file) return false;
    const int written = fprintf(file,
        "Producto: %s\nPerfil solicitado: %s\nModelo consultado: %s\n"
        "Consulta de modelo valida: %u\nLimite de memoria valido: %u\n"
        "Limite de aplicacion en bytes: %lu\nResultado configuracion CPU/L2: 0x%08lX\n"
        "Aceleracion solicitada en NEW: %u\n"
        "La configuracion solicitada no es una medicion independiente del reloj real.\n",
        KS_PRODUCTO, KS_PERFIL, estado->esNew ? "NEW" : "OLD",
        estado->modeloValido, estado->memoriaValida, (unsigned long)estado->memoriaLimiteBytes,
        (unsigned long)(u32)estado->resultadoCpu, KS_PERFIL_ACELERADO);
    const bool ok = written >= 0 && fflush(file) == 0;
    return fclose(file) == 0 && ok;
}
