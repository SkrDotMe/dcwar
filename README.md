# dcwar

Statistics on Russia's war of aggression against Ukraine, in your terminal. C11, no libraries. Runs on Linux.

![Overview: Russian losses for the latest day, averages and totals](docs/overview.png)

The eastern front, with changes over a year highlighted:

![Front line map of eastern Ukraine with newly occupied areas highlighted](docs/map.png)

Personnel losses by month, with a moving average and the year before:

![Bar chart of monthly personnel losses](docs/chart.png)

Screenshots taken on 17 December 2026.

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
| 4 | Chart: any category, from days to years. Compare with a moving average (`m`), the year before (`y`) or another category (`x`) |
| 5 | Air raids: launched and intercepted, by weapon type |
| 6 | Front line: map by month since April 2022 (PgUp/PgDn) with changes highlighted (`d`), occupied area, and events |
| 7 | Confirmed: visually confirmed losses, Russia and Ukraine |
| 8 | Records: highest days and months, comparison by year, next milestones (Enter) |
| 9 | News |

`g` goes to a date, `/` searches news and front line events, `r` fetches fresh data, `?` shows help, sources and the limits of the figures, `q` quits.

## Usage

```sh
dcwar                             # interactive view
dcwar --summary                   # latest situation as text
dcwar --report week               # last complete day, week, month, quarter or year
dcwar --milestones                # next round numbers and when they are expected
dcwar --search Pokrovsk           # news and front line events
dcwar --line                      # one line for a status bar
dcwar --csv month > losses.csv    # day, week, month, quarter or year
dcwar --json all > war.json       # everything as JSON
dcwar --update                    # fetch data and exit, suits cron
dcwar --offline                   # only data already downloaded
```

### JSON

`--json TOPIC` prints one topic: `summary`, `day`, `week`, `month`, `quarter`, `year`, `raids`, `front`, `events`, `oryx`, `milestones`, `news` or `all`. Added to another option, it prints that output as JSON, for example `dcwar --report week --json`. Dates are ISO 8601, and missing values are `null`.

```sh
dcwar --json summary | jq .losses.personnel.total
```

### Cron and tmux

```
0 * * * *   dcwar --update
0 10 * * 1  dcwar --report week | mail -s "War in Ukraine, weekly report" you@example.com
```

`--line` shows what has already been downloaded and does not wait for the network, so pair it with `--update` in cron. In `~/.tmux.conf`:

```
set -g status-right '#(dcwar --line)'
set -g status-right-length 90
```

## Good to know

- Loss figures are claims by the General Staff of Ukraine and have not been independently verified. The personnel figure includes both killed and wounded.
- Data is stored in `~/.cache/dcwar` (about 4 MB, plus about 0.5 MB for each older map you view). While open, the program checks for new data every 10 minutes.
- Milestone dates are projections from the average pace of the last 30 days.
- Colours look best with 256 colours. If they look coarse inside tmux or screen, the terminal outside probably reports only 8: check that `echo $TERM` prints something like `xterm-256color` before you start tmux or screen.
- The air raid dataset is updated with a delay at its source.
- The UN civilian casualty figures are entered by hand in `src/views.h`.
- The DeepState API is unofficial and may change. If a source does not respond, the program shows the data it fetched last.

## Code

`fetch.c` downloads, `json.c` parses, `data.c` calculates, `views.c` and `map.c` draw, `out.c` prints text, CSV and JSON, `term.c` drives the terminal. `make debug` builds with memory checks.
