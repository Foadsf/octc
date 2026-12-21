function b = createBorder(kind, varargin)
  // border of a frame, for its "border" property
  opt = list("", "", "", "", "", "", "");
  for k = 1:size(varargin), opt(k) = varargin(k); end
  select convstr(kind)
  case "line" then
    if opt(1) == "" then opt(1) = "black"; end
    if type(opt(2)) == 10 then opt(2) = 1; end
    if type(opt(3)) == 10 then opt(3) = %f; end
    b = tlist(["LineBorder", "color", "thickness", "rounded"], opt(1), opt(2), opt(3));
  case "titled" then
    if type(opt(1)) == 10 then opt(0) = tlist("NoBorder"); end
    b = tlist(["TitledBorder", "border", "title", "justification", "position", "font", "color"], opt(1), opt(2), opt(3), opt(4), opt(5), opt(6));
  case "etched" then b = tlist(["EtchedBorder", "type"], opt(1));
  case "bevel" then b = tlist(["BevelBorder", "type"], opt(1));
  case "soft_bevel" then b = tlist(["SoftBevelBorder", "type"], opt(1));
  case "compound" then b = tlist(["CompoundBorder", "outborder", "inborder"], opt(1), opt(2));
  case "empty" then b = tlist(["EmptyBorder", "position"], opt(1));
  case "matte" then b = tlist(["MatteBorder", "position", "color"], opt(1), opt(2));
  else b = tlist("NoBorder");
  end
endfunction
