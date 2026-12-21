function plot(varargin)
  // plot(y), plot(x, y [, "r--"] ...), plot(x, f), plot(axes, ...); f may be a function
  if size(varargin) == 0 then x = (0:0.1:2 * %pi)'; varargin = list(x, [sin(x), sin(2 * x), sin(3 * x)]); end
  if typeof(varargin(1)) == "handle" then sca(varargin(1)); varargin(1) = null(); end
  for k = 2:size(varargin)
    if type(varargin(k)) == 13 | type(varargin(k)) == 130 then varargin(k) = feval(varargin(k - 1), varargin(k)); end
    if type(varargin(k)) == 10 then if convstr(varargin(k)) == "thickness" then varargin(k) = "linewidth"; end; end
  end
  if type(varargin(1)) == 13 | type(varargin(1)) == 130 then x = linspace(-5, 5, 100); varargin = list(x, feval(x, varargin(1))); end
  %sci_grp();
  %gui_plot(varargin(:));
endfunction
