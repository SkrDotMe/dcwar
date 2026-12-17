# dcwar

Statistics on Russia's war of aggression against Ukraine, in your terminal. C11, no libraries. Runs on Linux.

## Install

You need `gcc`, `make` and `curl`.

```sh
make
sudo make install                    # installs to /usr/local/bin
make install PREFIX=$HOME/.local     # or just for yourself, without root
```

## Views

| Key | View |
|---|---|
| 1 | Overview: latest day, averages, change, front line, civilian casualties, news |
| 2 | Days: losses, air raids and front line events for every day |
| 3 | Periods: weeks, months, quarters and years |
| 4 | Chart: any category, from days to years, also as a running total |
| 5 | Air raids: launched and intercepted, by weapon type |
| 6 | Front line: map, occupied area by month, and events |
| 7 | Confirmed: visually confirmed losses, Russia and Ukraine |
| 8 | Records: highest days and months, comparison by year |
| 9 | News |

`g` goes to a date, `r` fetches fresh data, `?` shows help, sources and the limits of the figures, `q` quits.

## Usage

```sh
dcwar                             # interactive view
dcwar --summary                   # latest situation as text
dcwar --csv month > losses.csv    # day, week, month, quarter or year
dcwar --update                    # fetch data and exit, suits cron
dcwar --offline                   # only data already downloaded
```

## Good to know

- Loss figures are claims by the General Staff of Ukraine and have not been independently verified. The personnel figure includes both killed and wounded.
- Data is stored in `~/.cache/dcwar` (about 4 MB). While open, the program checks for new data every 10 minutes.
- The air raid dataset is updated with a delay at its source.
- The UN civilian casualty figures are entered by hand in `src/views.h`.
- The DeepState API is unofficial and may change. If a source does not respond, the program shows the data it fetched last.

## Code

`fetch.c` downloads, `json.c` parses, `data.c` calculates, `views.c` draws, `term.c` drives the terminal. `make debug` builds with memory checks.
