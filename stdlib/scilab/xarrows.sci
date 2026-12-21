function xarrows(nx, ny, arsize, style)
  // arrows from the odd to the even points
  nx = matrix(nx, 2, -1); ny = matrix(ny, 2, -1);
  if ~isdef("arsize", "local") then arsize = -1; end
  if ~isdef("style", "local") then style = 1; end
  L = max([max(nx) - min(nx), max(ny) - min(ny)]) / 40; if arsize > 0 then L = arsize; end
  %sci_grp(%f);
  for k = 1:size(nx, 2)
    d = [nx(2, k) - nx(1, k); ny(2, k) - ny(1, k)]; d = d / max(norm(d), 1e-300);
    p = [nx(2, k); ny(2, k)]; a = p - L * d + L / 3 * [-d(2); d(1)]; b = p - L * d - L / 3 * [-d(2); d(1)];
    %gui_plot([nx(1, k); p(1); a(1); b(1); p(1)], [ny(1, k); p(2); a(2); b(2); p(2)], "k-");
    e = gce(); c = e.children(1); c.foreground = style(min(k, size(style, "*")));
  end
endfunction
