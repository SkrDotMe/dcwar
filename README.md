# dcwar

Statistics on Russia's war of aggression against Ukraine, in your terminal. C11, no libraries. Runs on Linux.

![Overview: Russian losses for the latest day, averages and totals, air alerts, economy and news](docs/overview.png)

Air alerts by region, weather on the front line and the Russian economy:

![Regions under air alert, front line weather, oil price, rouble and key rate](docs/now.png)

The eastern front, with changes over a year highlighted and cities under air alert marked:

![Front line map of eastern Ukraine with newly occupied areas and air alerts highlighted](docs/map.png)

Personnel losses by month, with a moving average and the year before:

![Bar chart of monthly personnel losses](docs/chart.png)

Screenshots taken on 18 December 2026.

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
| 1 | Overview: latest day, averages, change, air alerts, front line, civilian casualties, economy, news |
| 2 | Days: losses, air raids and front line events for every day |
| 3 | Periods: weeks, months, quarters and years |
| 4 | Chart: any category, from days to years, and the oil price, rouble and Russian key rate. Compare with a moving average (`m`), the year before (`y`) or another category (`x`) |
| 5 | Air raids: launched and intercepted, by weapon type |
| 6 | Front line: map by month since April 2022 (PgUp/PgDn) with changes highlighted (`d`) and cities under air alert, occupied area, and events |
| 7 | Confirmed: visually confirmed losses, Russia and Ukraine |
| 8 | Records: highest days and months, comparison by year, next milestones (Enter) |
| 9 | News |
| 0 | Now: air alerts by region, weather on the front line, oil price, rouble and Russian key rate |

`g` goes to a date, `/` searches news and front line events, `r` fetches fresh data, `t` chooses a colour theme, `?` or `F1` shows help, sources and the limits of the figures, `q` quits.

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
dcwar --update                    # fetch what is out of date and exit, suits cron
dcwar --offline                   # only data already downloaded
dcwar --theme nord                # colour theme, for this time
```

### JSON

`--json TOPIC` prints one topic: `summary`, `day`, `week`, `month`, `quarter`, `year`, `raids`, `front`, `events`, `oryx`, `milestones`, `news`, `alerts`, `weather`, `economy` or `all`. Added to another option, it prints that output as JSON, for example `dcwar --report week --json`. Dates are ISO 8601, and missing values are `null`.

```sh
dcwar --json summary | jq .losses.personnel.total
```

### Cron and tmux

```
* * * * *   dcwar --update 2>/dev/null
0 10 * * 1  dcwar --report week | mail -s "War in Ukraine, weekly report" you@example.com
```

`--line` shows what has already been downloaded and does not wait for the network, so pair it with `--update` in cron. `--update` downloads only what is out of date, so running it every minute is fine. The number of regions under air alert is shown only if it is less than 10 minutes old. In `~/.tmux.conf`:

```
set -g status-right '#(dcwar --line)'
set -g status-right-length 120
```

## Themes

| Theme | |
|---|---|
| `default` | the original look, on the background of your terminal |
| `midnight` | dark blue with clear colors |
| `nord`, `gruvbox`, `dracula`, `solarized`, `tokyo-night`, `catppuccin`, `rose-pine` | the well-known palettes |
| `ember` | glowing reds and yellows |
| `paper`, `snow` | light: warm and cool |
| `green`, `amber` | old monitors |
| `contrast` | strong colors on black, the easiest to read |
| `colorblind` | nothing depends on telling red from green |
| `mono` | grays only |
| `terminal` | the 16 colors and the background of your terminal |
| `aurora`, `forest`, `candy`, `lagoon`, `neon`, `fjord`, `harvest` | more colorful ones |
| `slate`, `teletext` | calm grays; bright colors on black, like on an old TV |

Press `t` and go through them with the arrow keys:

- `shared` is the first one, and what dcwar uses if you choose nothing: the theme that
  the dc programs have in common, or `default` if there is none.
- `Enter` keeps the one on the screen for dcwar only, in `~/.config/dcwar/config`.
- `s` makes it the shared theme of all dc programs.
- `Esc` brings the old one back.

A new shared theme that is saved in another dc program is taken at once.

The areas on the front line map keep their own colours in every theme, so that they stay
easy to tell apart. `NO_COLOR` turns colours off.

### Settings shared by the dc programs

This is optional. All dc programs that know the file `~/.config/dc/config` take their
theme from there. `s` in the choice of themes makes it, or you can write it yourself:

```ini
theme = nord
background = theme   # or terminal: leave the background alone
color = auto         # or none, 16, 256, true
```

A theme on the command line or in the configuration file of dcwar goes before
it. Your own themes can be in `~/.config/dc/themes/NAME.theme`, with lines such as
`background = #101418`; the names of the colors are in `dckit.h`.

## Good to know

- Loss figures are claims by the General Staff of Ukraine and have not been independently verified. The personnel figure includes both killed and wounded.
- Data is stored in `~/.cache/dcwar` (about 4 MB, plus about 0.5 MB for each older map you view). While open, the program fetches news and air alerts every minute, the latest loss report every 15 minutes, the loss history every 30 minutes, air raids, the front line and weather every hour, and visually confirmed losses and economic figures every 6 hours. A source that fails is tried again within 10 minutes. `r` fetches everything at once.
- An air alert may cover only part of a region. Alerts come from an unofficial source and may be late or wrong. Never rely on this program for your safety.
- Economic figures are published with a delay of a few days. Periods show averages. Weather data by [Open-Meteo](https://open-meteo.com/) (CC BY 4.0).
- Milestone dates are projections from the average pace of the last 30 days.
- Colours look best with 256 colours. If they look coarse inside tmux or screen, the terminal outside probably reports only 8: check that `echo $TERM` prints something like `xterm-256color` before you start tmux or screen.
- The air raid dataset is updated with a delay at its source.
- The UN civilian casualty figures are entered by hand in `src/views.h`.
- The DeepState API is unofficial and may change. If a source does not respond, the program shows the data it fetched last.

## Code

`fetch.c` downloads, `json.c` parses, `data.c` calculates, `views.c` and `map.c` draw, `out.c` prints text, CSV and JSON, `term.c` drives the terminal. `dckit.h` is a copy of the themes and settings common to the dc programs. `make debug` builds with memory checks.

### Optional: libraries for the debug build

**You can skip this.** Building with `make`, installing and using dcwar do not need it.
Only `make debug`, a build for developers, uses AddressSanitizer and
UndefinedBehaviorSanitizer, which look for memory errors. If the linker then says
`cannot find libasan.so`, install them:

| System | Command |
|---|---|
| Fedora, RHEL, Rocky, Alma | `sudo dnf install libasan libubsan` |
| Debian, Ubuntu | `sudo apt install build-essential`, which has them |
