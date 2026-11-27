(defstruct item (a 5) b)
(defmethod score ((x item)) (item-a x))
(defmethod score (x) 17)
