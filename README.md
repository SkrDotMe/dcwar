# dcwar

Venäjän Ukrainaan kohdistaman hyökkäyssodan tilastot päätteessä. C11, ei kirjastoja. Toimii Linuxissa ja SSH:n yli.

## Asennus

Tarvitaan `gcc`, `make` ja `curl`.

```sh
make
make install        # kopioi ohjelman hakemistoon ~/.local/bin
```

## Käyttö SSH:n yli

```sh
ssh -t palvelin .local/bin/dcwar                  # selattava näkymä
ssh palvelin .local/bin/dcwar --tiivistelma       # viimeisin tilanne tekstinä
```

Pikakomento: lisää oman koneesi tiedostoon `~/.ssh/config`, niin `ssh sota` avaa ohjelman suoraan.

```
Host sota
    HostName palvelin
    RequestTTY yes
    RemoteCommand .local/bin/dcwar
```

## Näkymät

| Näppäin | Näkymä |
|---|---|
| 1 | Yleiskuva: viimeisin päivä, keskiarvot, muutos, rintama, siviiliuhrit, uutiset |
| 2 | Päivät: jokaisen päivän tappiot, ilmaiskut ja rintaman tapahtumat |
| 3 | Jaksot: viikot, kuukaudet, vuosineljännekset ja vuodet |
| 4 | Kaavio: mikä tahansa luokka, päivistä vuosiin, myös kertymänä |
| 5 | Ilmaiskut: laukaistut ja torjutut asetyypeittäin |
| 6 | Rintama: kartta, miehitetty pinta-ala kuukausittain ja tapahtumat |
| 7 | Vahvistetut: kuvista vahvistetut tappiot, Venäjä ja Ukraina |
| 8 | Ennätykset: suurimmat päivät ja kuukaudet, vuosivertailu |
| 9 | Uutiset |

`g` siirtyy päivään, `r` hakee tuoreet tiedot, `?` näyttää ohjeen, lähteet ja lukujen rajoitukset, `q` lopettaa.

## Muut valinnat

```sh
dcwar --csv kuukausi > tappiot.csv    # paiva, viikko, kuukausi, neljannes tai vuosi
dcwar --paivita                       # hae tiedot ja lopeta, sopii croniin
dcwar --ei-verkkoa                    # vain jo haetut tiedot
```

## Hyvä tietää

- Tappioluvut ovat Ukrainan yleisesikunnan ilmoituksia, eivät riippumattomasti vahvistettuja. Henkilöstöluku sisältää kaatuneet ja haavoittuneet.
- Tiedot tallentuvat hakemistoon `~/.cache/dcwar` (noin 5 Mt). Avoinna oleva ohjelma tarkistaa uudet tiedot 10 minuutin välein.
- Ilmaiskudata päivittyy lähteessä viiveellä.
- YK:n siviiliuhriluvut on kirjattu käsin tiedostoon `src/views.h`.
- DeepStaten rajapinta on epävirallinen ja voi muuttua. Jos jokin lähde ei vastaa, ohjelma näyttää viimeksi haetut tiedot.

## Koodi

`fetch.c` hakee, `json.c` jäsentää, `data.c` laskee, `views.c` piirtää, `term.c` ohjaa päätettä. `make debug` kääntää muistitarkistusten kanssa.
