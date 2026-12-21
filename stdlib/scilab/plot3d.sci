function plot3d(x, y, z, theta, alpha, leg, flag, ebox)
  // surface with faces of one colour
  demo = argn(2) == 0;
  if demo then x = linspace(-%pi, %pi, 40)'; y = x; z = sin(x) * cos(y'); theta = 70; alpha = 70; end
  if argn(2) == 1 then z = x; x = 1:size(z, 1); y = 1:size(z, 2); end
  if type(z) == 13 | type(z) == 130 then z = feval(x, y, z); end
  if ~isdef("theta", "local") then theta = 45; end
  if ~isdef("alpha", "local") then alpha = 35; end
  %sci_grp();
  if size(z, 1) == size(x, 1) & size(x, 1) > 1 & size(x, 2) > 1 & and(size(x) == size(z)) then  // facets, one per column
    for k = 1:size(x, 2), %gui_plot3(x([1:$ 1], k), y([1:$ 1], k), z([1:$ 1], k), "b-"); end
  else
    %gui_surf(x, y, z');
    e = %sci_ent(); e.color_mode = 2;
    if demo then f = gcf(); f.color_map = jetcolormap(64); e.color_flag = 1; end
    if isdef("flag", "local") then if flag(1) <> 0 then e.color_mode = flag(1); end; end
  end
  a = gca(); a.rotation_angles = [alpha, theta];
  if isdef("leg", "local") then
    l = strsplit(leg, "@"); nm = ["x_label" "y_label" "z_label"];
    for k = 1:min(3, size(l, "*")), h = get(a, nm(k)); h.text = l(k); end
  end
endfunction
