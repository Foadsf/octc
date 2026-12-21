function xgrid(c, thickness, style)
  // grid of the current axes in the given colour
  a = gca();
  if ~isdef("c", "local") then c = -1; end
  if c == -1 then a.grid = ones(1, 2 + (a.view == "3d")); else a.grid = c * ones(1, 2 + (a.view == "3d")); end
  if isdef("thickness", "local") then a.grid_thickness = thickness * ones(a.grid); end
  if isdef("style", "local") then a.grid_style = style * ones(a.grid); end
endfunction
