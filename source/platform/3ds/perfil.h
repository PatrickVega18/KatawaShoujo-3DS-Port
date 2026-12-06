#ifndef KS_PERFIL_H
#define KS_PERFIL_H
#include <3ds.h>

typedef struct {
    bool esNew;
    bool modeloValido;
    bool memoriaValida;
    u32 memoriaLimiteBytes;
    Result resultadoCpu;
} PerfilEstado;

/* Primero inicia libctru... luego guardamos qué aceptó la consola... mejor mirar que adivinar. */
void perfilInit(PerfilEstado *estado);
const char *perfilNombre(void);
bool perfilGuardarDiagnostico(const PerfilEstado *estado, const char *ruta);
#endif
