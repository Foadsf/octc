function y = interpln(xyd, x)
  // linear interpolation in the table [x; y], extended linearly outside
  if size(xyd, 1) <> 2 then xyd = xyd'; end
  xd = xyd(1, :); yd = xyd(2, :); n = size(xd, 2);
  y = zeros(x);
  for i = 1:size(x, "*")
    k = min(max(size(find(xd <= x(i)), "*"), 1), n - 1);
    y(i) = yd(k) + (x(i) - xd(k)) * (yd(k + 1) - yd(k)) / (xd(k + 1) - xd(k));
  end
endfunction
