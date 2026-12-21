function [r, q] = cdfnor(job, varargin)
  // [P, Q] = cdfnor("PQ", X, Mean, Std), X = cdfnor("X", Mean, Std, P, Q)
  if job == "PQ" then
    z = (varargin(1) - varargin(2)) ./ varargin(3);
    r = erfc(-z / sqrt(2)) / 2; q = erfc(z / sqrt(2)) / 2;
  elseif job == "X" then
    p = varargin(3); z = zeros(p);
    for i = 1:size(p, "*"), z(i) = sqrt(2) * erfinv(2 * p(i) - 1); end
    r = varargin(1) + varargin(2) .* z;
  else
    error("cdfnor: only the ""PQ"" and ""X"" jobs are supported by octc");
  end
endfunction
