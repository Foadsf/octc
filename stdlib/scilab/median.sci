function m = median(x, orien)
  if argn(2) == 1 then
    if x == [] then m = %nan; return; end
    s = gsort(x(:), "g", "i");
    n = size(s, "*");
    if modulo(n, 2) == 1 then m = s((n + 1) / 2); else m = (s(n / 2) + s(n / 2 + 1)) / 2; end
  else
    if orien == "c" | orien == 2 then x = x.'; end
    m = zeros(1, size(x, 2));
    for j = 1:size(x, 2), m(j) = median(x(:, j)); end
    if orien == "c" | orien == 2 then m = m.'; end
  end
endfunction
