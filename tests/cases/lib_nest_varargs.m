function varargout = lib_nest_varargs(varargin)
  nin_outer = nargin;
  function varargout = inner(varargin)
    for k = 1:nargout
      varargout{k} = numel(varargin) + nin_outer + k;
    end
  end
  [varargout{1:3}] = inner(1, 2);
end
