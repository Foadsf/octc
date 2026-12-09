classdef Reduce
  methods (Static)
    function s = sum_all(src)
      s = sum(src.values(:));
    end
    function r = describe(src)
      switch class(src)
        case 'store.Table'
          r = sprintf('table(%dx%d)', size(src.values, 1), size(src.values, 2));
        otherwise
          r = 'unknown';
      end
    end
  end
end
