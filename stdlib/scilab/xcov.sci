function [c, ind] = xcov(x, varargin)
  for k = 1:size(varargin)
    if type(varargin(k)) <> 10 & size(varargin(k), "*") > 1 then varargin(k) = varargin(k) - mean(varargin(k)); end
  end
  [c, ind] = xcorr(x - mean(x), varargin(:));
endfunction
