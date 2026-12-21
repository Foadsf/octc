function [r, q] = cdff(job, varargin)
  if job == "PQ" then
    f = varargin(1); m = varargin(2); n = varargin(3); r = zeros(f);
    for i = 1:size(f, "*"), r(i) = %sci_pbeta(m * f(i) / (m * f(i) + n), m / 2, n / 2); end
    q = 1 - r;
  else
    error("cdff: only the ""PQ"" job is supported by octc");
  end
endfunction
