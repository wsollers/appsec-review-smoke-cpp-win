output "resource_group_name" {
  description = "Provisioned Azure resource group name."
  value       = azurerm_resource_group.studio.name
}

output "network_security_group_id" {
  description = "Studio network security group resource ID."
  value       = azurerm_network_security_group.studio.id
}

output "storage_account_name" {
  description = "Blob storage account name for title and catalog assets."
  value       = azurerm_storage_account.studio_blobs.name
}

output "storage_primary_blob_endpoint" {
  description = "Primary blob service endpoint URL."
  value       = azurerm_storage_account.studio_blobs.primary_blob_endpoint
}

output "title_storage_container_url" {
  description = "Endpoint URL for the title-storage blob container."
  value       = "${azurerm_storage_account.studio_blobs.primary_blob_endpoint}${azurerm_storage_container.title_storage.name}"
}

output "mods_container_url" {
  description = "Endpoint URL for the community mods blob container."
  value       = "${azurerm_storage_account.studio_blobs.primary_blob_endpoint}${azurerm_storage_container.mods.name}"
}

output "acr_login_server" {
  description = "Container registry login server hostname."
  value       = azurerm_container_registry.studio.login_server
}

output "aks_cluster_name" {
  description = "Provisioned AKS cluster name."
  value       = azurerm_kubernetes_cluster.studio.name
}

output "aks_cluster_fqdn" {
  description = "Public FQDN for the AKS control plane."
  value       = azurerm_kubernetes_cluster.studio.fqdn
}
