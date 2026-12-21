function [r, q] = cdfgam(job, varargin)
  if job == "PQ" then
    x = varargin(1); r = zeros(x); q = zeros(x);
    for i = 1:size(x, "*"), [r(i), q(i)] = %sci_pgamma(x(i) * varargin(3), varargin(2)); end
  elseif job == "X" then
    p = varargin(3); r = zeros(p);
    deff("p=%sci_f(x,a)", "p=%sci_pgamma(x,a)");
    for i = 1:size(p, "*"), r(i) = %sci_cdfinv(list(%sci_f, varargin(1)), p(i), 0, 1) / varargin(2); end
  else
    error("cdfgam: only the ""PQ"" and ""X"" jobs are supported by octc");
  end
endfunction
