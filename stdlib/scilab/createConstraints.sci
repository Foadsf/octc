function c = createConstraints(kind, varargin)
  // constraints of a control inside a frame or figure with a layout
  opt = list([], [], [], [], [], []);
  for k = 1:size(varargin), opt(k) = varargin(k); end
  select convstr(kind)
  case "gridbag" then
    dflt = list([0, 0, 0, 0], [1, 1], "none", "center", [0, 0], [-1, -1]);
    for k = 1:6, if isempty(opt(k)) then opt(k) = dflt(k); end; end
    c = tlist(["GridBagConstraints", "grid", "weight", "fill", "anchor", "padding", "preferredsize"], opt(1), opt(2), opt(3), opt(4), opt(5), opt(6));
  case "border" then
    if isempty(opt(1)) then opt(1) = "center"; end
    if isempty(opt(2)) then opt(2) = [-1, -1]; end
    c = tlist(["BorderConstraint", "position", "preferredsize"], opt(1), opt(2));
  case "grid" then c = tlist("GridConstraints");
  case "nolayout" then c = tlist("NoLayoutConstraint");
  else error(msprintf("%s: Wrong value for input argument #%d: Must be in the set {%s}.\n", "createConstraints", 1, "''nolayout'', ''border'', ''grid'', ''gridbag''"));
  end
endfunction
