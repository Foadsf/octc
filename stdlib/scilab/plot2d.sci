function plot2d(x, y, style, strf, leg, rect, nax, logflag)
  // curves given by columns; style: color numbers, negative values draw markers
  if argn(2) == 0 then x = (0:0.1:2 * %pi)'; y = [sin(x), sin(2 * x), sin(3 * x)]; end
  if ~isdef("y", "local") then y = x; x = (1:size(y, 1))'; if size(y, 1) == 1 then x = 1:size(y, 2); end; end
  if type(y) == 13 | type(y) == 130 then y = feval(x, y); end
  if size(y, 1) == 1 then y = y'; end
  if size(x, 1) == 1 then x = x'; end
  n = size(y, 2);
  if ~isdef("style", "local") then style = 1:n; end
  c = ["k" "b" "g" "c" "r" "m" "y"]; mk = ["." "+" "x" "o" "*" "d" "^" "v" "s"];
  %sci_grp();
  for j = 1:n
    s = style(min(j, size(style, "*")));
    if s <= 0 then f = "k" + mk(modulo(-s, 9) + 1); else f = c(modulo(s - 1, 7) + 1) + "-"; end
    xj = x(:, min(j, size(x, 2)));
    if isdef("logflag", "local") then
      select logflag
      case "ln" then %gui_semilogx(xj, y(:, j), f);
      case "nl" then %gui_semilogy(xj, y(:, j), f);
      case "ll" then %gui_loglog(xj, y(:, j), f);
      else %gui_plot(xj, y(:, j), f);
      end
    else
      %gui_plot(xj, y(:, j), f);
    end
  end
  if isdef("leg", "local") then if leg <> "" then l = strsplit(leg, "@"); legend(l'); end; end
  if isdef("rect", "local") then %gui_axis([rect(1), rect(3), rect(2), rect(4)]); end
endfunction
