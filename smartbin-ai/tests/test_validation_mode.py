import unittest

import torch
from torch import nn

from smartbin.train import predict_batches, train_epoch


class ValidationModeTest(unittest.TestCase):
    def test_validation_keeps_batchnorm_frozen_until_training_resumes(self):
        batchnorm = nn.BatchNorm1d(3)
        model = nn.Sequential(batchnorm, nn.Linear(3, 3))
        optimizer = torch.optim.SGD(model.parameters(), lr=0.1)
        batch = (torch.full((4, 3), 5.0), torch.tensor([0, 1, 2, 0]))
        buffers = {name: value.clone() for name, value in batchnorm.named_buffers()}

        expected, predicted, confidence = predict_batches(model, [batch], "cpu")

        self.assertFalse(model.training)
        self.assertEqual(expected, batch[1].tolist())
        self.assertEqual(len(predicted), len(confidence))
        self.assertEqual(len(predicted), 4)
        for name, value in batchnorm.named_buffers():
            torch.testing.assert_close(value, buffers[name])

        train_epoch(model, [batch], optimizer, nn.CrossEntropyLoss(), "cpu",
                    freeze=False, teacher=None, alpha=0.0, temp=1.0)
        self.assertTrue(model.training)
        self.assertEqual(batchnorm.num_batches_tracked.item(), 1)
