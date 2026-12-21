function [ind, occ, info] = dsearch(x, s, ch)
  // class numbers of the elements of x: intervals (continuous) or values (discrete) of s
  if argn(2) < 3 then ch = "c"; end
  ind = zeros(x); info = 0;
  if ch == "c" then
    n = size(s, "*") - 1; occ = zeros(1, n);
    for i = 1:size(x, "*")
      k = 0;
      if x(i) >= s(1) & x(i) <= s(n + 1) then k = max(1, size(find(s < x(i)), "*")); occ(k) = occ(k) + 1; else info = info + 1; end
      ind(i) = k;
    end
  else
    n = size(s, "*"); occ = zeros(1, n);
    for i = 1:size(x, "*")
      k = find(s == x(i));
      if k == [] then info = info + 1; else ind(i) = k(1); occ(k(1)) = occ(k(1)) + 1; end
    end
  end
  occ = matrix(occ, 1, -1);
endfunction
