# Ippon pack - an example of what a content pack can hold

A school of brawlers with a bench, a tournament of their own, and nothing compiled.

```powershell
.\builds\windows-x64-dev\NekketsuSoccer.exe .\original\nekketsu_soccer_j.nes --content content --content mods\ippon
```

It uses the moves, rules and stadiums of `content/`. On the title menu, SELECT
chooses the tournament "Brawl cup", with a story of its own (`scenes/`), and its team comes with it; in practice the team is
on the list's second page, and SELECT on the team list chooses the rules "Brawl".

In a match SELECT does a player's technique: the captain shakes the ground, Yasuo turns
into a whirlwind, Taro runs off with the ball, Hidetoshi calls it,
Kinji shoots from the air.
