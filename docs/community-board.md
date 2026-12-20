# The community board

Fratio's Report button sends a report to the [community board](https://fratio-board.fratio.workers.dev/) straight from the tab on the Frame. No account, no browser. The board's page shows each reported game and what people said about it at each shape (16:9, 16:10, 21:9 or 32:9). The game cards in Fratio show the same totals.

## The open data

Every report is public. Use it for anything.

- [reports.csv](https://fratio-board.fratio.workers.dev/reports.csv) and [reports.jsonl](https://fratio-board.fratio.workers.dev/reports.jsonl): every report, one per line.
- [community.json](https://fratio-board.fratio.workers.dev/community.json): the totals for each game and shape. Fratio downloads this file once a day for its game cards.

`app/tools/build_community.py` adds up the reports the same way the board does, with only Python's standard library, so you can check the totals yourself:

```sh
python3 app/tools/build_community.py --board --out totals.json
```

It saves a copy of every report in `board/data/reports.jsonl` and writes the totals to `totals.json`.

## What a report holds

The game and its Steam appid, the shape it was played at, four answers (the picture, how it ran, menus and HUD, controller and quitting) and what Fratio saw: the size the game drew, its engine, the Proton and Fratio versions, how long the last session was, and how Fratio widened it. There's no free text, so nobody can post text or links. Game names on the page come from Steam, not from the report.

## What the board keeps

No names, no accounts, and no IP addresses in the data. Two things are kept besides the reports:

- A hash of a random id that Fratio makes once on each Frame. It's linked to nothing. It lets the board count each Frame once per game and shape, using that Frame's newest report.
- A hash of the IP address a report came from, so one person can't pose as many Frames. It's made with a key that changes every day, both are deleted after two days, and it's never in the open data.

## Fake reports

Anyone can fake a report, so the board compares reports with each other and holds back the ones that look fake. A held report isn't counted, and it isn't deleted either: it's still in the open data, with its `counted` column set to 0. I don't list the exact checks, because that would make them easier to get around.
