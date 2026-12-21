function [p, err] = datafit(varargin)
  // [p, err] = datafit([imp,] G, Z, p0): G(p, z) is the misfit at the measurement z = Z(:, i)
  k = 1;
  if type(varargin(1)) == 1 then k = 2; end
  G = varargin(k); Z = varargin(k + 1);
  if type(Z) <> 1 then Z = varargin(k + 2); k = k + 1; end
  p0 = varargin(k + 2);
  if size(varargin) > k + 2 & size(p0, 1) == size(p0, 2) & type(varargin(k + 3)) == 1 & size(p0, 1) <> 1 then p0 = varargin(k + 3); end
  [p, v] = %sci_lm(list(%sci_misfit, G, Z), p0);
  err = sum(v .^ 2);
endfunction
