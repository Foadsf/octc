function f = createBorderFont(name, fsize, weight, angle)
  if ~isdef("name", "local") then name = ""; end
  if ~isdef("fsize", "local") then fsize = 11; end
  if ~isdef("weight", "local") then weight = "normal"; end
  if ~isdef("angle", "local") then angle = "normal"; end
  f = tlist(["FontBorder", "name", "size", "weight", "angle"], name, fsize, weight, angle);
endfunction
