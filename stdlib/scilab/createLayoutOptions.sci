function c = createLayoutOptions(kind, a, b)
  // options of a layout: spaces between the controls and, for "grid", rows and columns
  select convstr(kind)
  case "grid" then
    if ~isdef("a", "local") then a = [0, 0]; end
    if ~isdef("b", "local") then b = [0, 0]; end
    c = tlist(["OptGrid", "grid", "padding"], a, b);
  case "border" then
    if ~isdef("a", "local") then a = [0, 0]; end
    c = tlist(["OptBorder", "padding"], a);
  case "gridbag" then c = tlist("OptGridBag");
  else c = tlist("OptNoLayout");
  end
endfunction
