function [r, q] = cdfchi(job, varargin)
  if job == "PQ" then
    x = varargin(1); r = zeros(x); q = zeros(x);
    for i = 1:size(x, "*"), [r(i), q(i)] = %sci_pgamma(x(i) / 2, varargin(2) / 2); end
  elseif job == "X" then
    r = cdfgam("X", varargin(1) / 2, 0.5, varargin(2), varargin(3));
  else
    error("cdfchi: only the ""PQ"" and ""X"" jobs are supported by octc");
  end
endfunction
