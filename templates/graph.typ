// OpenSet supplies the page width and the DOT string as data.
#import "@preview/diagraph:0.3.8": render
#set page(width: page-width, height: auto, margin: 12pt, fill: none)
#set text(font: "DejaVu Sans Mono", size: 13pt)
#let defaults = ```dot
  graph [nodesep=0.24, ranksep=0.38, fontcolor="#66869a"]
  node [shape=circle, width=0.43, margin="0.045,0.03", style=filled, fillcolor="#174f56",
        fontcolor="#ffffff", color="#339786", penwidth=1.6]
  edge [penwidth=1.7, color="#66869a", fontcolor="#66869a", arrowsize=0.72]
```
#let graph = render(
  source.replace("{", "{\n" + defaults.text + "\n", count: 1),
  math-mode: "text", fail-on: "error",
)
#context {
  let size = measure(graph)
  let zoom = calc.min(1.4, (page-width - 24pt) / size.width, page-width * 0.67 / size.height)
  align(center, scale(zoom * 100%, reflow: true, graph))
}
