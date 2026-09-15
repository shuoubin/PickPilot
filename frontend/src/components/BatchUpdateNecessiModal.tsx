import React, { useEffect, useMemo, useState } from "react";
import { useQuery } from "@tanstack/react-query";
import { Alert, Modal, Select, Typography } from "antd";
import { submitBatchNecessiUpdate } from "../api/batchApi";
import { queryKeys } from "../api/queryKeys";
import { getServerVersions } from "../api/serverApi";
import { useApiMutation } from "../hooks/useApiMutation";
import type { WorkstationInfo } from "../types/workstation";
import { compareDotVersions } from "../utils/compareDotVersions";
import {
  encodeVersionOption,
  parseVersionOption,
} from "../utils/versionOption";

export interface BatchNecessiEntry {
  workstation: WorkstationInfo;
  serverId: string;
}

interface BatchUpdateNecessiModalProps {
  open: boolean;
  onClose: () => void;
  /** 选中的工位及其托管服务器（版本列表取首台服务器的合并列表） */
  entries: BatchNecessiEntry[];
  /** 提交成功：清空选择并打开任务面板 */
  onSubmitted: () => void;
}

// 「批量更新 necessi」弹窗：同一版本应用到所有选中工位。远程镜像时由
// 后端任务按服务器去重拉取（最长约 10 分钟），随后逐工位部署；
// 本地镜像仅在各服务器已有该镜像时可用
const BatchUpdateNecessiModal: React.FC<BatchUpdateNecessiModalProps> = ({
  open,
  onClose,
  entries,
  onSubmitted,
}) => {
  const [versionOption, setVersionOption] = useState<string>("");
  const firstServerId = entries[0]?.serverId ?? null;

  const versionListQuery = useQuery({
    queryKey: queryKeys.serverVersions(firstServerId),
    queryFn: () => getServerVersions({ id: firstServerId ?? "" }),
    enabled: open && firstServerId != null,
  });

  useEffect(() => {
    if (!open) {
      setVersionOption("");
    }
  }, [open]);

  const versionOptions = useMemo(() => {
    const list = versionListQuery.data?.versions ?? [];
    const byNewest = (a: { version: string }, b: { version: string }) =>
      compareDotVersions(b.version, a.version);
    const localVersions = list
      .filter((item) => item.is_local)
      .slice()
      .sort(byNewest);
    const remoteVersions = list
      .filter((item) => !item.is_local)
      .slice()
      .sort(byNewest);
    const groups: {
      label: string;
      options: { value: string; label: string }[];
    }[] = [];
    if (localVersions.length > 0) {
      groups.push({
        label: "本地镜像",
        options: localVersions.map((item) => ({
          value: encodeVersionOption(true, item.version),
          label: item.version,
        })),
      });
    }
    if (remoteVersions.length > 0) {
      groups.push({
        label: "远程镜像",
        options: remoteVersions.map((item) => ({
          value: encodeVersionOption(false, item.version),
          label: item.version,
        })),
      });
    }
    return groups;
  }, [versionListQuery.data]);

  const parsed = parseVersionOption(versionOption);

  const submitMutation = useApiMutation({
    mutationFn: submitBatchNecessiUpdate,
    successMessage: (response) => response.message || "批量任务已提交",
    errorPrefix: "提交批量任务失败",
    onSuccess: () => {
      setVersionOption("");
      onClose();
      onSubmitted();
    },
  });

  const handleOk = () => {
    if (!parsed) {
      return;
    }
    submitMutation.mutate({
      version: parsed.version,
      is_local: parsed.isLocal,
      items: entries.map((entry) => ({
        workstation_id: entry.workstation.workstation_id,
        server_id: entry.serverId,
      })),
    });
  };

  return (
    <Modal
      title={`批量更新 necessi（${entries.length} 个工位）`}
      open={open}
      onOk={handleOk}
      onCancel={onClose}
      okText="更新"
      cancelText="取消"
      confirmLoading={submitMutation.isPending}
      okButtonProps={{ disabled: !versionOption || versionListQuery.isPending }}
      width={560}
    >
      <Alert
        type="warning"
        showIcon
        style={{ marginBottom: 16 }}
        message={
          parsed?.isLocal
            ? "本地镜像：仅各服务器已有该镜像时可用，缺镜像的工位将失败"
            : "远程镜像：将先在每台服务器上拉取镜像（最长约 10 分钟），随后逐工位更新"
        }
      />
      {versionListQuery.isError ? (
        <Alert
          type="error"
          showIcon
          style={{ marginBottom: 16 }}
          message={versionListQuery.error.message}
        />
      ) : null}
      {versionListQuery.data?.message ? (
        <Alert
          type="warning"
          showIcon
          style={{ marginBottom: 16 }}
          message={versionListQuery.data.message}
        />
      ) : null}
      <Select
        style={{ width: "100%" }}
        placeholder="选择目标版本"
        value={versionOption || undefined}
        onChange={(value) => setVersionOption(value)}
        loading={versionListQuery.isPending}
        options={versionOptions}
        notFoundContent={
          versionListQuery.isPending ? "加载中..." : "暂无可用镜像"
        }
      />
      <Typography.Paragraph
        type="secondary"
        style={{ marginTop: 12, marginBottom: 0 }}
      >
        目标工位：{entries.map((entry) => entry.workstation.name).join("、")}
      </Typography.Paragraph>
    </Modal>
  );
};

export default BatchUpdateNecessiModal;
