/* Datan haku verkosta paikalliseen välimuistiin curl-ohjelmalla. */
#ifndef FETCH_H
#define FETCH_H
#include <stdbool.h>
#include <sys/types.h>
const char *cache_path(const char *name);       /* kiertävä puskuri */
bool  cache_init(void);
/* Hakee vanhentuneet tiedostot. Viestit (rivejä) kirjoitetaan fd:hen:
 *   P teksti = edistyminen, E teksti = virhe, L = lataa data uudelleen. */
int   update_all(bool force, int fd);
/* Sama lapsiprosessissa; *fd saa putken lukupään. -1 = ei käynnistynyt. */
pid_t update_start(bool force, int *fd);
#endif
