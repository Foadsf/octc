classdef Leaf < Node
  properties
    weight = 1;
  end
  methods
    function obj = Leaf(name, weight)
      obj@Node(name, weight * 10);
      obj.weight = weight;
    end
    function r = kind(obj)
      r = 'leaf';
    end
    function r = describe(obj)
      base = describe@Node(obj);
      r = [base ' w=' num2str(obj.weight)];
    end
  end
end
